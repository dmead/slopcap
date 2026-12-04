#include "app/mount_pane.hpp"

#include "app/focus_controller.hpp"
#include "app/theme.hpp"
#include "mounts/mount_log.hpp"
#include "mounts/open_mount.hpp"
#include "mounts/transport.hpp"

#include <QApplication>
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
#include <QTime>
#include <QTimer>
#include <QVBoxLayout>

#include <cmath>
#include <initializer_list>
#include <utility>

namespace slopcap::app {

namespace {

using Kind = mounts::MountSetting::Kind;

}  // namespace

MountPane::MountPane(devices::Mount& mount, FocusController& fc, QWidget* parent) : QWidget(parent), mount_(mount), fc_(fc) {
    // Three columns across the page: the connection, the mount's own settings, and the log with the width that is left
    // (its lines are long), so what a setting did can be read beside it.
    auto* columns = new QHBoxLayout(this);
    columns->setContentsMargins(16, 16, 16, 16);
    columns->setSpacing(32);
    auto column = [&](const QString& title, int minWidth, int maxWidth, int stretch) {
        auto* box = new QWidget;
        box->setMinimumWidth(minWidth);
        if (maxWidth) box->setMaximumWidth(maxWidth);
        auto* l = new QVBoxLayout(box);
        l->setContentsMargins(0, 0, 0, 0);
        l->setSpacing(8);
        l->addWidget(theme::section(title));
        columns->addWidget(box, stretch);
        return l;
    };

    // ---- connection
    auto* v = column("Mount", 260, 340, 2);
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
        else fc_.connectServer();                              // INDI's, on the Focuser page's server
        refresh();
    });

    // which mount: what drives it is picked from the kinds SlopCap knows, and where it is from the serial ports found
    // on this computer (or typed: a network address, a speed). The two make the spec --mount takes. No port is opened
    // or written to until the mount is connected, and none is picked for the user.
    auto* cv = v;
    cv->addWidget(theme::label("Driver", "muted"));
    driver_ = new QComboBox;
    driver_->setAccessibleName("Mount driver");
    for (const auto& [key, text] : std::initializer_list<std::pair<const char*, const char*>>{
             {"", "INDI server's mount"},
             {"onstep", "OnStep"},
             {"lx200", "Meade LX200 or OnStep (asks which)"},
             {"lx200-classic", "Meade LX200 classic"},
             {"lx200-meade", "Meade Autostar / LX200GPS"},
             {"nexstar", "Celestron hand controller"},
             {"synscan", "Sky-Watcher SynScan hand controller"},
             {"skywatcher", "Sky-Watcher mount itself (USB, EQDIR, Wi-Fi)"},
             {"synscan-app", "SynScan app"},
             {"sim", "Simulated mount"}})
        driver_->addItem(text, QString(key));
    driver_->setToolTip("What drives the mount: the INDI server's driver (the server is the Focuser page's), or one of SlopCap's own");
    cv->addWidget(driver_);
    portLabel_ = theme::label("Port", "muted");
    cv->addWidget(portLabel_);
    auto* portRow = new QHBoxLayout;
    portRow->setSpacing(8);
    port_ = new QComboBox;
    port_->setEditable(true);
    port_->setInsertPolicy(QComboBox::NoInsert);
    port_->setProperty("role", "mono");
    port_->setAccessibleName("Mount port");
    port_->lineEdit()->setAccessibleName("Mount port");
    port_->setToolTip("The list has this computer's serial ports. Typed: PORT@BAUD for another speed (COM6@230400), "
                      "tcp://HOST for OnStep's Wi-Fi, udp://192.168.4.1 for a Sky-Watcher's Wi-Fi");
    portRow->addWidget(port_, 1);
    again_ = theme::button("");
    again_->setIcon(theme::refreshIcon());
    again_->setIconSize(QSize(18, 18));
    again_->setFixedWidth(40);
    again_->setAccessibleName("Refresh");
    again_->setToolTip("Refresh: list the serial ports again, e.g. after plugging the mount in");
    portRow->addWidget(again_);
    cv->addLayout(portRow);
    auto_ = new QCheckBox("Connect at start");
    cv->addWidget(auto_);
    auto* note = theme::label("SlopCap can't tell which port the mount is on without writing to it, which it doesn't do until "
                              "you connect: pick the mount's port yourself. A Sky-Watcher driven directly needs the site, in "
                              "Options.",
                              "dim");
    note->setWordWrap(true);
    cv->addWidget(note);
    cv->addStretch(1);
    // a port is taken when it's finished or picked, not letter by letter: a half-typed one would close the mount that
    // is open
    connect(driver_, &QComboBox::activated, this, [this] {
        showPort();
        emit edited();
    });
    connect(port_->lineEdit(), &QLineEdit::editingFinished, this, &MountPane::edited);
    connect(port_, &QComboBox::activated, this, &MountPane::edited);
    connect(again_, &QPushButton::clicked, this, &MountPane::refreshPorts);
    connect(auto_, &QCheckBox::toggled, this, &MountPane::edited);
    refreshPorts();
    showPort();

    // ---- the mount's own settings
    auto* sv = column("The mount's own settings", 300, 420, 3);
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
    auto* lv = column("Log", 320, 0, 5);
    auto* filters = new QHBoxLayout;
    hidePolls_ = new QCheckBox("Hide status polls");
    hidePolls_->setChecked(true);
    hidePolls_->setToolTip("The position and status reads made every second");
    errorsOnly_ = new QCheckBox("Errors only");
    filters->setSpacing(12);
    auto* copy = theme::button("Copy all");
    auto* clear = theme::button("Clear");
    filters->addWidget(hidePolls_);
    filters->addWidget(errorsOnly_);
    filters->addStretch(1);
    filters->addWidget(copy);
    filters->addWidget(clear);
    lv->addLayout(filters);
    log_ = new QPlainTextEdit;
    log_->setReadOnly(true);
    log_->setFont(theme::monoFont());
    log_->setLineWrapMode(QPlainTextEdit::NoWrap);
    log_->setMaximumBlockCount(static_cast<int>(mounts::MountLog::kMax));
    log_->setStyleSheet(QString("QPlainTextEdit { background: %1; border: 1px solid %2; border-radius: 6px; font-size: 11px; }")
                            .arg(theme::kGround.name(), theme::kLine.name()));
    lv->addWidget(log_, 1);
    auto* logNote = theme::label("Every command SlopCap's own mount driver sent (>) and the reply (<), errors (!!) and notes (--). "
                                 "The session log has the errors too; the commands only at debug level.",
                                 "dim");
    logNote->setWordWrap(true);
    lv->addWidget(logNote);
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
    const QSignalBlocker b1(driver_), b2(port_), b3(auto_);
    if (spec() != s.mountSpec.trimmed()) showSpec(s.mountSpec);
    auto_->setChecked(s.mountAutoConnect);
    refresh();
}

void MountPane::writeTo(Settings& s) const {
    s.mountSpec = spec();
    s.mountAutoConnect = auto_->isChecked();
}

QString MountPane::spec() const {
    const QString kind = driver_->currentData().toString();
    const QString text = port_->currentText().trimmed();
    return kind.isEmpty() || kind == "sim" || text.isEmpty() ? kind : kind + ":" + text;
}

void MountPane::showSpec(const QString& spec) {
    const QSignalBlocker b1(driver_), b2(port_);
    const QString s = spec.trimmed();
    const qsizetype colon = s.indexOf(':');
    const QString kind = colon < 0 ? s : s.left(colon);
    // (a line added for a spec that is none of the kinds is taken away when another is shown)
    while (driver_->count() > 0 && driver_->itemData(driver_->count() - 1, Qt::UserRole + 1).toBool()) driver_->removeItem(driver_->count() - 1);
    int at = driver_->findData(kind);
    QString where = colon < 0 ? QString() : s.mid(colon + 1);
    if (at < 0 || !mounts::isBuiltInMount(s.toStdString())) {
        // not one of SlopCap's own: INDI's, as it is taken (kept as it was written, on a line of its own)
        if (s.isEmpty()) {
            at = 0;
        } else {
            driver_->addItem(s + " (INDI server's mount)", s);
            at = driver_->count() - 1;
            driver_->setItemData(at, true, Qt::UserRole + 1);
        }
        where.clear();
    }
    driver_->setCurrentIndex(at);
    const int i = port_->findText(where);
    port_->setCurrentIndex(where.isEmpty() ? -1 : i);
    if (i < 0 || where.isEmpty()) port_->setEditText(where);
    showPort();
}

void MountPane::refreshPorts() {
    const QString held = port_->currentText().trimmed();
    const QSignalBlocker block(port_);
    port_->clear();
    for (const auto& p : mounts::listSerialPorts()) port_->addItem(QString::fromStdString(p));
    // never the first port found by itself: the one that was there, or none
    const int i = held.isEmpty() ? -1 : port_->findText(held);
    port_->setCurrentIndex(i);
    if (i < 0) port_->setEditText(held);
}

void MountPane::showPort() {
    const QString kind = driver_->currentData().toString();
    const bool own = mounts::isBuiltInMount(kind.toStdString()) && kind != "sim";
    portLabel_->setVisible(own);
    port_->setVisible(own);
    again_->setVisible(own);
    port_->lineEdit()->setPlaceholderText(kind == "synscan-app" ? "this computer, or udp://HOST"
                                          : kind == "onstep"    ? "Port, or tcp://HOST"
                                          : kind == "skywatcher" ? "Port, or udp://192.168.4.1"
                                                                 : "Pick the mount's port");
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

void MountPane::showLog() {
    pullLog();
    log_->moveCursor(QTextCursor::End);
    if (isVisible()) emit logShown();
}

void MountPane::opened() {
    if (mount_.hasSettings()) mount_.readSettings();
}

void MountPane::showEvent(QShowEvent* e) {
    QWidget::showEvent(e);
    pullLog();
    logTimer_->start();
    emit logShown();   // (the log is a column of the page: in view whenever the page is)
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
        auto* none = theme::label(mount_.ready() ? "SlopCap can't change this mount's own settings. The log has what was sent and said."
                                                 : "Connect the mount to see its settings. The log says what happened so far.",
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
