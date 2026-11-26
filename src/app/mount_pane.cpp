#include "app/mount_pane.hpp"

#include "app/focus_controller.hpp"
#include "app/theme.hpp"
#include "mounts/mount_log.hpp"
#include "mounts/transport.hpp"

#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDateTime>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QTime>
#include <QTimer>
#include <QVBoxLayout>

#include <cmath>

namespace slopcap::app {

namespace {

using Kind = mounts::MountSetting::Kind;

}  // namespace

MountPane::MountPane(devices::Mount& mount, FocusController& fc, QWidget* parent) : QWidget(parent), mount_(mount), fc_(fc) {
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(16, 16, 16, 16);
    v->setSpacing(12);
    v->addWidget(theme::section("Mount"));
    auto* top = new QHBoxLayout;
    top->setSpacing(8);
    state_ = theme::label("", "muted");
    state_->setWordWrap(true);
    connect_ = theme::button("Connect");
    top->addWidget(state_, 1);
    top->addWidget(connect_, 0, Qt::AlignTop);
    v->addLayout(top);
    connect(connect_, &QPushButton::clicked, this, [this] {
        if (mount_.builtIn()) mount_.close();                  // let go of the port
        else if (mount_.builtInSpec()) mount_.openBuiltIn();   // SlopCap's own driver
        else fc_.connectFocuser(fc_.server());                 // INDI's, on the focuser's server
        refresh();
    });

    v->addWidget(theme::segmented({"Connection", "Settings", "Log"}, parts_));
    parts_->button(Connection)->setChecked(true);
    parts_->button(OwnSettings)->setToolTip("The mount's own settings, where SlopCap can change them");
    parts_->button(Log)->setToolTip("Every command, reply and error");
    pages_ = new QStackedWidget;
    v->addWidget(pages_, 1);
    connect(parts_, &QButtonGroup::idClicked, this, [this](int id) { showPart(static_cast<Part>(id)); });

    // ---- connection
    auto* connection = new QWidget;
    auto* cv = new QVBoxLayout(connection);
    cv->setContentsMargins(0, 0, 0, 0);
    cv->setSpacing(8);
    cv->addWidget(theme::label("Driver", "muted"));
    spec_ = new QLineEdit;
    spec_->setProperty("role", "mono");
    spec_->setPlaceholderText("INDI, on the focuser's server");
    spec_->setAccessibleName("Mount driver");
    cv->addWidget(spec_);
    auto_ = new QCheckBox("Connect at start");
    cv->addWidget(auto_);
    QStringList ports;
    for (const auto& p : mounts::listSerialPorts()) ports << QString::fromStdString(p);
    auto* note = theme::label(QString("Empty for the INDI server's mount (the server is the Focuser pane's), or one SlopCap drives "
                                      "itself: lx200:PORT (Meade, OnStep), onstep:tcp://HOST (OnStep's Wi-Fi), nexstar:PORT "
                                      "(Celestron hand controller), synscan:PORT (Sky-Watcher hand controller), skywatcher:PORT "
                                      "or skywatcher:udp://192.168.4.1 (a Sky-Watcher's own USB or Wi-Fi; needs the site, in "
                                      "Options), synscan-app (the SynScan app), sim. Serial ports here: %1.")
                                  .arg(ports.isEmpty() ? QString("none") : ports.join(", ")),
                              "dim");
    note->setWordWrap(true);
    cv->addWidget(note);
    cv->addStretch(1);
    pages_->addWidget(connection);
    // a name is taken when it's finished, not letter by letter: a half-typed one would close the mount that is open
    connect(spec_, &QLineEdit::editingFinished, this, &MountPane::edited);
    connect(auto_, &QCheckBox::toggled, this, &MountPane::edited);

    // ---- the mount's own settings
    auto* settingsPage = new QWidget;
    auto* sv = new QVBoxLayout(settingsPage);
    sv->setContentsMargins(0, 0, 0, 0);
    sv->setSpacing(8);
    status_ = theme::label("", "muted");
    status_->setWordWrap(true);
    status_->setVisible(false);
    sv->addWidget(status_);
    auto* buttons = new QWidget;
    ownButtons_ = buttons;
    auto* flow = new theme::FlowLayout(buttons);   // (side by side where the pane is wide enough)
    auto* reread = theme::button("Read from the mount");
    auto* applyButton = theme::button("Apply changes", "accent");
    applyButton->setToolTip("Write the settings you changed to the mount (and nothing else)");
    flow->addWidget(reread);
    flow->addWidget(applyButton);
    sv->addWidget(buttons);
    scroll_ = new QScrollArea;
    scroll_->setWidgetResizable(true);
    scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll_->setFrameShape(QFrame::NoFrame);
    sv->addWidget(scroll_, 1);
    pages_->addWidget(settingsPage);
    connect(reread, &QPushButton::clicked, this, [this] {
        say("Reading from the mount…");
        mount_.readSettings();
    });
    connect(applyButton, &QPushButton::clicked, this, &MountPane::applyOwn);
    connect(&mount_, &devices::Mount::settingsRead, this, [this] {
        if (asking_) stale_ = true;
        else showRead();
    });
    connect(&mount_, &devices::Mount::failed, this, [this](const QString& why) {
        say("<span style='color:#ff6b6b'>" + why.toHtmlEscaped() + "</span>");
    });

    // ---- log
    auto* logPage = new QWidget;
    auto* lv = new QVBoxLayout(logPage);
    lv->setContentsMargins(0, 0, 0, 0);
    lv->setSpacing(8);
    auto* filters = new QHBoxLayout;
    hidePolls_ = new QCheckBox("Hide status polls");
    hidePolls_->setChecked(true);
    hidePolls_->setToolTip("The position and status reads made every second");
    errorsOnly_ = new QCheckBox("Errors only");
    filters->addWidget(hidePolls_);
    filters->addWidget(errorsOnly_);
    filters->addStretch(1);
    lv->addLayout(filters);
    log_ = new QPlainTextEdit;
    log_->setReadOnly(true);
    log_->setFont(theme::monoFont());
    log_->setLineWrapMode(QPlainTextEdit::NoWrap);
    log_->setMaximumBlockCount(static_cast<int>(mounts::MountLog::kMax));
    log_->setStyleSheet(QString("QPlainTextEdit { background: %1; border: 1px solid %2; border-radius: 6px; font-size: 11px; }")
                            .arg(theme::kGround.name(), theme::kLine.name()));
    lv->addWidget(log_, 1);
    auto* logButtons = new QHBoxLayout;
    logButtons->setSpacing(6);
    auto* copy = theme::button("Copy all");
    auto* clear = theme::button("Clear");
    logButtons->addStretch(1);
    logButtons->addWidget(copy);
    logButtons->addWidget(clear);
    lv->addLayout(logButtons);
    auto* logNote = theme::label("Every command SlopCap's own mount driver sent (>) and the reply (<), errors (!!) and notes (--). "
                                 "The session log has the errors too; the commands only at debug level.",
                                 "dim");
    logNote->setWordWrap(true);
    lv->addWidget(logNote);
    pages_->addWidget(logPage);
    auto refilter = [this] {
        logSeq_ = 0;
        log_->clear();
        pullLog();
    };
    connect(hidePolls_, &QCheckBox::toggled, this, refilter);
    connect(errorsOnly_, &QCheckBox::toggled, this, refilter);
    connect(copy, &QPushButton::clicked, this, [this] { QApplication::clipboard()->setText(log_->toPlainText()); });
    connect(clear, &QPushButton::clicked, this, [this] {
        mounts::MountLog::instance().clear();
        log_->clear();
    });
    // the log follows the mount while the pane shows (showEvent, hideEvent): hidden, nothing reads it
    logTimer_ = new QTimer(this);
    logTimer_->setInterval(500);
    connect(logTimer_, &QTimer::timeout, this, &MountPane::pullLog);
    pullLog();

    connect(&mount_, &devices::Mount::readyChanged, this, &MountPane::refresh);
    connect(&mount_, &devices::Mount::stateChanged, this, &MountPane::refresh);
    connect(&fc_, &FocusController::focuserChanged, this, &MountPane::refresh);   // the INDI connection, shared with the focuser
    hasOwn_ = mount_.hasSettings();
    wasReady_ = mount_.ready();
    rebuild();
    refresh();
    if (hasOwn_) {
        say("Reading from the mount…");
        mount_.readSettings();
    }
}

void MountPane::setFrom(const Settings& s) {
    const QSignalBlocker b1(spec_), b2(auto_);
    if (spec_->text().trimmed() != s.mountSpec) spec_->setText(s.mountSpec);
    auto_->setChecked(s.mountAutoConnect);
    refresh();
}

void MountPane::writeTo(Settings& s) const {
    s.mountSpec = spec_->text().trimmed();
    s.mountAutoConnect = auto_->isChecked();
}

void MountPane::refresh() {
    const bool ok = mount_.ready(), indi = fc_.indi().isConnected();
    QString text;
    if (ok) {
        text = "Connected · " + mount_.device();
    } else if (mount_.builtInSpec()) {
        text = mount_.builtIn() ? "Connecting to " + mount_.spec() + "… (again every 10 s until it answers)" : "Not connected · " + mount_.spec();
    } else {
        text = indi ? (mount_.device().isEmpty() ? QString("INDI connected · no mount yet") : "Connecting to " + mount_.device() + "…")
                    : "Not connected · INDI at " + fc_.server();
    }
    state_->setText(text);
    // INDI's mount comes and goes with the server, which is the Focuser pane's to disconnect
    connect_->setVisible(mount_.builtIn() || mount_.builtInSpec() || !indi);
    connect_->setText(mount_.builtIn() ? "Disconnect" : "Connect");
    connect_->setToolTip(mount_.builtIn() ? "Stop what moves and let go of the mount's port" : QString());
    // its own settings come and go with the mount: read when one that has them connects while the pane shows (else
    // when the pane opens), emptied when it's gone
    const bool has = mount_.hasSettings();
    if (has != hasOwn_) {
        hasOwn_ = has;
        if (!has && asking_) stale_ = true;   // (as a read under an open question)
        else if (!has) showRead();
        else if (isVisible()) {
            say("Reading from the mount…");
            mount_.readSettings();
        } else {
            rebuild();   // (hidden: read when the pane opens)
        }
    } else if (!has && ok != wasReady_) {
        rebuild();   // (what the empty page says)
    }
    wasReady_ = ok;
}

void MountPane::showPart(Part p) {
    parts_->button(p)->setChecked(true);
    pages_->setCurrentIndex(p);
    if (p == Log) {
        pullLog();
        if (isVisible()) emit logShown();
    }
}

MountPane::Part MountPane::part() const { return static_cast<Part>(pages_->currentIndex()); }

void MountPane::opened() {
    if (mount_.hasSettings()) mount_.readSettings();
}

void MountPane::showEvent(QShowEvent* e) {
    QWidget::showEvent(e);
    pullLog();
    logTimer_->start();
    if (part() == Log) emit logShown();
}

void MountPane::hideEvent(QHideEvent* e) {
    logTimer_->stop();
    QWidget::hideEvent(e);
}

void MountPane::showRead() {
    read_ = mount_.settings();
    rebuild();
    if (mount_.hasSettings())
        say("Read from the mount at " + QTime::currentTime().toString("HH:mm:ss") + ". Changes are written only when you press Apply.");
    else say({});
}

void MountPane::say(const QString& text) {
    status_->setText(text);
    status_->setVisible(!text.isEmpty());
}

void MountPane::rebuild() {
    editors_.clear();
    ownButtons_->setVisible(mount_.hasSettings());   // nothing to read or apply on a mount without settings of its own
    auto* page = new QWidget;
    auto* pv = new QVBoxLayout(page);
    pv->setContentsMargins(0, 0, 8, 0);   // (clear of the scroll bar)
    pv->setSpacing(6);
    if (!mount_.hasSettings()) {
        auto* none = theme::label(mount_.ready() ? "SlopCap can't change this mount's own settings. Log has what was sent and said."
                                                 : "Connect the mount to see its settings. Log says what happened so far.",
                                  "muted");
        none->setWordWrap(true);
        pv->addWidget(none);
    }
    QString group;
    QFormLayout* form = nullptr;
    for (const auto& s : read_) {
        if (QString::fromStdString(s.group) != group || !form) {
            group = QString::fromStdString(s.group);
            pv->addSpacing(8);
            pv->addWidget(theme::section(group));
            form = new QFormLayout;
            form->setLabelAlignment(Qt::AlignLeft);
            form->setRowWrapPolicy(QFormLayout::WrapLongRows);   // the pane is a column: a long name goes above its field
            pv->addLayout(form);
        }
        const QString key = QString::fromStdString(s.key), label = QString::fromStdString(s.label), help = QString::fromStdString(s.help);
        const QString value = QString::fromStdString(s.value);
        QWidget* w = nullptr;
        switch (s.kind) {
            case Kind::Number: {
                auto* b = new QDoubleSpinBox;
                b->setRange(s.min, s.max);
                b->setDecimals(s.decimals);
                if (!s.unit.empty()) b->setSuffix(" " + QString::fromStdString(s.unit));
                b->setValue(value.toDouble());
                w = b;
                break;
            }
            case Kind::Choice: {
                auto* c = new QComboBox;
                for (const auto& [val, text] : s.choices) c->addItem(QString::fromStdString(text), QString::fromStdString(val));
                c->setCurrentIndex(std::max(0, c->findData(value)));
                w = c;
                break;
            }
            case Kind::Toggle: {
                auto* c = new QCheckBox;
                c->setChecked(value == "1");
                w = c;
                break;
            }
            case Kind::Text: {
                auto* e = new QLineEdit(value);
                w = e;
                break;
            }
            case Kind::Info: {
                auto* l = theme::label(value, "mono");
                l->setWordWrap(true);
                l->setTextInteractionFlags(Qt::TextSelectableByMouse);
                w = l;
                break;
            }
            case Kind::Action: {
                auto* b = theme::button(label);
                connect(b, &QPushButton::clicked, this, [this, key, help] {
                    if (help.contains('?')) {
                        const auto q = help.left(help.lastIndexOf('.') + 1).trimmed(), ask = help.mid(help.lastIndexOf('.') + 1).trimmed();
                        // a read that comes in while the question is open waits for it: rebuilding the page now would
                        // delete this button in the middle of its click
                        asking_ = true;
                        const bool yes = QMessageBox::question(this, "Mount", q + "\n\n" + ask) == QMessageBox::Yes;
                        asking_ = false;
                        if (stale_) {
                            stale_ = false;
                            QMetaObject::invokeMethod(this, &MountPane::showRead, Qt::QueuedConnection);
                        }
                        if (!yes) return;
                    }
                    act(key);
                });
                w = b;
                break;
            }
        }
        w->setToolTip(help);
        w->setAccessibleName(label);
        editors_[s.key] = w;
        if (s.kind == Kind::Action) form->addRow(w);
        else form->addRow(label, w);
    }
    pv->addStretch(1);
    scroll_->setWidget(page);
}

QString MountPane::valueOf(const QString& key) const {
    const auto it = editors_.find(key.toStdString());
    if (it == editors_.end()) return {};
    if (auto* b = qobject_cast<QDoubleSpinBox*>(it->second)) return QString::number(b->value(), 'f', b->decimals());
    if (auto* c = qobject_cast<QComboBox*>(it->second)) return c->currentData().toString();
    if (auto* t = qobject_cast<QCheckBox*>(it->second)) return t->isChecked() ? "1" : "0";
    if (auto* e = qobject_cast<QLineEdit*>(it->second)) return e->text().trimmed();
    if (auto* l = qobject_cast<QLabel*>(it->second)) return l->text();
    return {};
}

void MountPane::edit(const QString& key, const QString& value) {
    const auto it = editors_.find(key.toStdString());
    if (it == editors_.end()) return;
    if (auto* b = qobject_cast<QDoubleSpinBox*>(it->second)) b->setValue(value.toDouble());
    else if (auto* c = qobject_cast<QComboBox*>(it->second)) c->setCurrentIndex(std::max(0, c->findData(value)));
    else if (auto* t = qobject_cast<QCheckBox*>(it->second)) t->setChecked(value == "1");
    else if (auto* e = qobject_cast<QLineEdit*>(it->second)) e->setText(value);
}

void MountPane::applyOwn() {
    int changes = 0;
    for (const auto& s : read_) {
        if (s.kind == Kind::Info || s.kind == Kind::Action) continue;
        const QString now = valueOf(QString::fromStdString(s.key)), was = QString::fromStdString(s.value);
        const bool same = s.kind == Kind::Number ? std::abs(now.toDouble() - was.toDouble()) < 0.5 * std::pow(10.0, -s.decimals) : now == was;
        if (same) continue;
        mount_.changeSetting(QString::fromStdString(s.key), now);
        ++changes;
    }
    say(changes ? QString("Sent %1 change%2; reading them back…").arg(changes).arg(changes == 1 ? "" : "s") : "Nothing changed");
}

void MountPane::act(const QString& key) {
    mount_.changeSetting(key, {});
    say("Sent; reading back…");
}

void MountPane::pullLog() {
    const auto entries = mounts::MountLog::instance().since(logSeq_);
    if (entries.empty()) return;
    QStringList lines;
    for (const auto& e : entries) {
        logSeq_ = e.seq;
        using K = mounts::MountLog::Kind;
        if (errorsOnly_->isChecked() && e.kind != K::Error) continue;
        if (hidePolls_->isChecked() && e.kind == K::Poll) continue;
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(e.at.time_since_epoch()).count();
        const QString t = QDateTime::fromMSecsSinceEpoch(ms).toString("HH:mm:ss.zzz");
        const char* mark = e.kind == K::Exchange || e.kind == K::Poll ? ">  " : e.kind == K::Error ? "!! " : "-- ";
        lines << t + "  " + mark + QString::fromStdString(e.text);
    }
    if (lines.isEmpty()) return;
    const bool atEnd = !log_->verticalScrollBar() || log_->verticalScrollBar()->value() == log_->verticalScrollBar()->maximum();
    log_->appendPlainText(lines.join('\n'));
    if (atEnd) log_->moveCursor(QTextCursor::End);
}

QString MountPane::logText() const { return log_->toPlainText(); }

}  // namespace slopcap::app
