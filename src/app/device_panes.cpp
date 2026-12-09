#include "app/device_panes.hpp"

#include "app/cameras_page.hpp"
#include "app/device_box.hpp"
#include "app/focus_controller.hpp"
#include "app/solve_catalogue.hpp"
#include "app/star_catalogue.hpp"
#include "app/temperature_graph.hpp"
#include "app/theme.hpp"

#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDesktopServices>
#include <QDoubleSpinBox>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QTimer>
#include <QVBoxLayout>

#include <cmath>
#include <vector>

namespace slopcap::app {

namespace {

/// A pane's columns, side by side from the left: a pane has the window's width, and fields as wide as that would be
/// no easier to read, so each subject has a column of a comfortable width and the rest stays empty.
std::vector<QVBoxLayout*> columns(QWidget* pane, int count) {
    auto* h = new QHBoxLayout(pane);
    h->setContentsMargins(16, 16, 16, 16);
    h->setSpacing(40);
    std::vector<QVBoxLayout*> out;
    for (int i = 0; i < count; ++i) {
        auto* box = new QWidget;
        box->setMinimumWidth(280);
        box->setMaximumWidth(380);
        auto* v = new QVBoxLayout(box);
        v->setContentsMargins(0, 0, 0, 0);
        v->setSpacing(12);
        h->addWidget(box, 1);
        out.push_back(v);
    }
    h->addStretch(1);
    return out;
}

/// A field under its name, as wide as its column.
void field(QVBoxLayout* v, const QString& name, QWidget* w) {
    auto* box = new QVBoxLayout;
    box->setSpacing(4);
    box->addWidget(theme::label(name, "muted"));
    box->addWidget(w);
    w->setAccessibleName(name);
    v->addLayout(box);
}

void note(QVBoxLayout* v, const QString& text) {
    auto* l = theme::label(text, "dim");
    l->setWordWrap(true);
    v->addWidget(l);
}

/// A number that counts when it's finished (Enter, the arrows, leaving the box), not at every digit typed.
QDoubleSpinBox* number(double lo, double hi, int decimals, const QString& suffix) {
    auto* b = new QDoubleSpinBox;
    b->setRange(lo, hi);
    b->setDecimals(decimals);
    b->setSuffix(suffix);
    b->setKeyboardTracking(false);
    b->setProperty("role", "mono");
    return b;
}

void put(QDoubleSpinBox* b, double v) {
    const QSignalBlocker block(b);
    b->setValue(v);
}

/// The box's value; `was` when that is what the box shows, rounded to its decimals: a value kept more exactly than the
/// box shows it doesn't change because another field did.
double read(const QDoubleSpinBox* b, double was) { return std::abs(b->value() - was) < 0.5 * std::pow(10.0, -b->decimals()) ? was : b->value(); }

}  // namespace

// ---------------------------------------------------------------- FocuserPane

namespace {

const QString kDash = "—";

/// A column of the Focuser page's body, under a heading.
QVBoxLayout* part(QHBoxLayout* body, const QString& title, int minWidth, int maxWidth, int stretch, QWidget** box = nullptr) {
    auto* w = new QWidget;
    w->setMinimumWidth(minWidth);
    w->setMaximumWidth(maxWidth);
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(10);
    v->addWidget(theme::section(title));
    body->addWidget(w, stretch, Qt::AlignTop);
    if (box) *box = w;
    return v;
}

}  // namespace

FocuserPane::FocuserPane(FocusController& fc, QWidget* parent) : QWidget(parent), fc_(fc) {
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(16, 16, 16, 16);
    auto* frame = new QFrame;
    frame->setObjectName("deviceArea");
    frame->setStyleSheet(QString("QFrame#deviceArea { border: 1px solid %1; border-radius: 8px; }").arg(theme::kLine.name()));
    outer->addWidget(frame);
    outer->addStretch(1);
    auto* v = new QVBoxLayout(frame);
    v->setContentsMargins(14, 12, 14, 12);
    v->setSpacing(10);

    // which focuser, as the Cameras page's areas say which camera
    auto* top = new QHBoxLayout;
    top->setSpacing(8);
    auto* title = theme::section("Focuser");
    title->setFixedWidth(250);   // (its box where the cameras' boxes are)
    top->addWidget(title);
    box_ = new DeviceBox("Pick a focuser");
    box_->setMinimumWidth(320);
    box_->setMaximumWidth(620);
    box_->setAccessibleName("Focuser");
    box_->setToolTip("The focusers found on this computer's USB (a ZWO EAF), the INDI server's (the server is under Settings), "
                     "and the kinds on a serial port, which are given their port under the box: SlopCap doesn't write to a "
                     "port to see what is on it");
    box_->same = [](const QString& a, const QString& b) {
        auto key = [](const QString& s) { return s == "eaf:0" ? QString("eaf") : s == "gemini" ? QString("myfp2") : s; };
        return key(a) == key(b);
    };
    top->addWidget(box_, 1);
    again_ = theme::button("");
    again_->setIcon(theme::refreshIcon());
    again_->setIconSize(QSize(18, 18));
    again_->setFixedWidth(40);
    again_->setAccessibleName("Refresh");
    again_->setToolTip("Refresh: list the focusers again, e.g. after plugging one in");
    top->addWidget(again_);
    connect_ = theme::button("Connect");
    connect_->setMinimumWidth(110);
    top->addWidget(connect_);
    top->addStretch(0);
    v->addLayout(top);
    message_ = theme::label("", "muted");
    message_->setWordWrap(true);
    message_->setStyleSheet("color: #ff6b6b;");
    message_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    message_->setVisible(false);
    v->addWidget(message_);
    // a focuser on a serial port: which port and at what speed, or its address on the network (under the box)
    portRow_ = new QWidget;
    auto* pr = new QHBoxLayout(portRow_);
    pr->setContentsMargins(250 + 8, 0, 0, 0);
    pr->setSpacing(8);
    ports_ = new PortPicker("Focuser", true, false);
    ports_->setKind("tcp", false);
    ports_->setMinimumWidth(320);
    ports_->setMaximumWidth(620);
    pr->addWidget(ports_, 1);
    pr->addSpacing(40 + 8 + 110);   // (the refresh and Connect buttons' room: the boxes end where the one above does)
    pr->addStretch(0);
    v->addWidget(portRow_);
    connect(again_, &QPushButton::clicked, this, &FocuserPane::refreshList);
    connect(connect_, &QPushButton::clicked, this, &FocuserPane::connectOrDisconnect);
    // picked from the list: the focuser to connect, now and at the next start
    connect(box_, &QComboBox::activated, this, &FocuserPane::pickedNow);
    connect(ports_, &PortPicker::edited, this, &FocuserPane::pickedNow);

    auto* body = new QHBoxLayout;
    body->setSpacing(28);
    // what the focuser is and where it is, read-only
    facts_ = new FactsGrid;
    facts_->setMinimumWidth(400);
    facts_->setMaximumWidth(520);
    body->addWidget(facts_, 5, Qt::AlignTop);

    // SlopCap's settings for it: the same whichever focuser it is
    auto* sv = part(body, "Settings", 240, 320, 3);
    server_ = new QLineEdit;
    server_->setProperty("role", "mono");
    field(sv, "INDI server", server_);
    auto_ = new QCheckBox("Connect at start");
    auto_->setToolTip("Connect the focuser chosen above when SlopCap starts");
    sv->addWidget(auto_);
    backlash_ = new QSpinBox;
    backlash_->setRange(0, 5000);
    backlash_->setSuffix(" steps");
    backlash_->setKeyboardTracking(false);
    backlash_->setProperty("role", "mono");
    field(sv, "Backlash", backlash_);
    approach_ = new QComboBox;
    approach_->addItems({"Outward (increasing position)", "Inward (decreasing position)"});
    field(sv, "Final approach", approach_);
    umStep_ = number(0, 100, 2, " µm/step");
    umStep_->setSpecialValueText("unknown");
    field(sv, "Focuser step", umStep_);
    note(sv, "INDI server: the computer and port where INDI runs a focuser's driver (and the mount's), for the focuser named "
             "indi. Backlash and final approach: every move finishes in that direction, overshooting by the backlash first when "
             "it comes from the other side, so a position means the same focus each time. Step: with the focal ratio (Options), "
             "the critical focus zone on the focus sweep.");

    // the settings kept in the focuser itself (an EAF's): written to it as they are changed, shown as it then has them
    auto* ov = part(body, "The focuser's own", 200, 280, 2, &ownBox_);
    maxStep_ = new QSpinBox;
    maxStep_->setRange(1, 10'000'000);
    maxStep_->setGroupSeparatorShown(true);
    maxStep_->setSuffix(" steps");
    maxStep_->setKeyboardTracking(false);
    maxStep_->setProperty("role", "mono");
    field(ov, "Maximum step", maxStep_);
    reverse_ = new QCheckBox("Reverse direction");
    reverse_->setToolTip("The focuser runs the other way round: for a focuser mounted on the other side of the tube");
    ov->addWidget(reverse_);
    beep_ = new QCheckBox("Beep when it moves");
    ov->addWidget(beep_);
    ownBacklash_ = new QSpinBox;
    ownBacklash_->setRange(0, 255);
    ownBacklash_->setSuffix(" steps");
    ownBacklash_->setKeyboardTracking(false);
    ownBacklash_->setProperty("role", "mono");
    field(ov, "Its own backlash", ownBacklash_);
    note(ov, "Kept in the focuser, and written to it when changed here. Its own backlash is the focuser's, apart from SlopCap's "
             "(Settings): with SlopCap's in use, 0 here keeps the two from adding up.");
    auto changeOwn = [this] {
        auto want = fc_.focuser().ownSettings();
        if (!want) return;
        want->maxStep = maxStep_->value();
        want->reverse = reverse_->isChecked();
        want->beep = beep_->isChecked();
        want->backlash = ownBacklash_->value();
        message_->setVisible(false);
        fc_.focuser().setOwnSettings(*want);   // (what it has then: showOwn(), on ownSettingsChanged)
    };
    connect(maxStep_, &QSpinBox::valueChanged, this, changeOwn);
    connect(ownBacklash_, &QSpinBox::valueChanged, this, changeOwn);
    connect(reverse_, &QCheckBox::clicked, this, changeOwn);
    connect(beep_, &QCheckBox::clicked, this, changeOwn);
    connect(&fc_.focuser(), &devices::Focuser::ownSettingsChanged, this, &FocuserPane::showOwn);

    // the focuser's temperature probe: focus moves with the tube's temperature
    auto* tv = part(body, "Temperature", 280, 520, 4);
    temperature_ = theme::label(kDash, "monoLarge");
    temperature_->setAccessibleName("Focuser temperature");
    tv->addWidget(temperature_);
    graph_ = new TemperatureGraph;
    graph_->setMinimumHeight(200);
    graph_->setMaximumHeight(300);
    tv->addWidget(graph_, 1);
    note(tv, "The focuser's own probe, where it has one, over the last hour. Focus shifts as the telescope cools: a fall of a "
             "degree or two since the last sweep is a reason to run another.");
    body->addStretch(1);
    v->addLayout(body);

    sampleTimer_ = new QTimer(this);
    connect(sampleTimer_, &QTimer::timeout, this, &FocuserPane::sample);
    sampleTimer_->start(5000);   // (the page open or not: the graph has a past when it is opened)
    connect(&fc_.focuser(), &devices::Focuser::temperatureChanged, this, [this] {
        if (graph_->samples().empty()) sample();   // the first one at once
        else refresh();
    });
    connect(&fc_.focuser(), &devices::Focuser::readyChanged, this, &FocuserPane::sample);
    // what went wrong, in plain words under the box, until the next try
    connect(&fc_.focuser(), &devices::Focuser::failed, this, [this](const QString& why) {
        QString text = why.endsWith('.') ? why : why + ".";
        // a focuser that is plugged in and doesn't open is usually held by another program (N.I.N.A.'s ASCOM driver)
        if (why.contains("there is no port"))
            text += " The refresh button lists the ports that are there.";
        else if (fc_.spec() != "indi" && fc_.spec() != "sim" && isFocuserDriverSpec(fc_.spec().toStdString()) && !fc_.focuser().ready() &&
                 !why.contains("was closed"))
            text += " Another program may be using it (N.I.N.A., the maker's own): disconnect the focuser there, or close that program, "
                    "then Connect again.";
        setMessage(text);
    });
    connect(&fc_.indi(), &devices::IndiClient::errorOccurred, this, [this](const QString& why) {
        if (fc_.spec() == "indi" && !fc_.focuser().ready()) setMessage(QString("The INDI server at %1: %2.").arg(fc_.server(), why));
    });

    // a name is taken when it's finished, not letter by letter: each new one reconnects
    connect(server_, &QLineEdit::editingFinished, this, &FocuserPane::edited);
    connect(auto_, &QCheckBox::toggled, this, &FocuserPane::edited);
    connect(backlash_, &QSpinBox::valueChanged, this, &FocuserPane::edited);
    connect(approach_, &QComboBox::currentIndexChanged, this, &FocuserPane::edited);
    connect(umStep_, &QDoubleSpinBox::valueChanged, this, &FocuserPane::edited);
    connect(&fc_, &FocusController::focuserChanged, this, &FocuserPane::refresh);
    setChoices(false);
    choose(fc_.spec());
    showOwn();
    refresh();
}

namespace {

/// One of the makers whose focusers are on a serial port ("myfp2"): a kind the page lists, to be given its port.
bool serialKind(const QString& kind) {
    for (const auto& l : serialFocuserKinds())
        if (QString::fromStdString(l).section(' ', 0, 0, QString::SectionSkipEmpty) == kind) return true;
    return false;
}

}  // namespace

void FocuserPane::setChoices(bool look) {
    looked_ = look;
    // What was found: the focusers an SDK reports as plugged in (asked when the list is looked at: `look`). Then the
    // ways to a focuser that can't be found by looking: the INDI server's, and each maker of serial focusers, whose
    // port is picked under the box (no port is written to to see what is on it). The simulated one says what it is.
    std::vector<DeviceBox::Choice> lines;
    if (look)
        for (const auto& l : listSdkFocusers()) {
            const QString line = QString::fromStdString(l);
            const QString spec = line.section(' ', 0, 0, QString::SectionSkipEmpty);
            if (spec.startsWith("(") || spec == "sim") continue;   // "(no ZWO EAF found)": not a device
            lines.push_back({spec, line.simplified(), true});
        }
    listedServer_ = server_->text().trimmed().isEmpty() ? fc_.server() : server_->text().trimmed();
    lines.push_back({});   // (a rule: the focusers found above it)
    lines.push_back({"indi", QString("INDI server's focuser (%1)").arg(listedServer_), true});
    for (const auto& l : serialFocuserKinds()) {
        const QString line = QString::fromStdString(l);
        lines.push_back({line.section(' ', 0, 0, QString::SectionSkipEmpty), line.section(' ', 1, -1, QString::SectionSkipEmpty).simplified() + ", on a serial port…", true});
    }
    lines.push_back({"sim", "Simulated focuser", true});
    box_->setChoices(lines);
    showPorts();
}

void FocuserPane::refreshList() {
    setChoices(true);
    ports_->refreshPorts();
}

void FocuserPane::choose(const QString& spec) {
    const QString s = spec.trimmed();
    const qsizetype colon = s.indexOf(':');
    QString kind = colon < 0 ? s : s.left(colon);
    if (kind == "gemini") kind = "myfp2";   // (the Gemini EAF is a myFocuserPro2 controller)
    if (serialKind(kind)) {
        const QSignalBlocker block(ports_);
        box_->choose(kind);
        ports_->setWhere(colon < 0 ? QString() : s.mid(colon + 1));
    } else {
        box_->choose(s);
    }
    showPorts();
}

QString FocuserPane::chosen() const {
    const QString kind = box_->chosen();
    if (!serialKind(kind)) return kind;
    const QString where = ports_->where();
    return where.isEmpty() ? kind : kind + ":" + where;
}

void FocuserPane::showPorts() { portRow_->setVisible(serialKind(box_->chosen())); }

void FocuserPane::pickedNow() {
    showPorts();
    setMessage({});
    if (serialKind(box_->chosen()) && !ports_->chosen()) return;   // not a focuser yet: its port is still to pick
    picked_ = chosen();
    emit edited();
}

void FocuserPane::setMessage(const QString& text) {
    message_->setText(text);
    message_->setVisible(!text.isEmpty());
}

QString FocuserPane::message() const { return message_->isHidden() ? QString() : message_->text(); }

QString FocuserPane::fact(const QString& name) const { return facts_->fact(name); }

void FocuserPane::connectOrDisconnect() {
    if (fc_.linked()) {
        fc_.disconnectFocuser();
        return;
    }
    const QString spec = chosen();
    if (spec.isEmpty()) {
        setMessage("Pick a focuser from the list first.");
        return;
    }
    if (serialKind(box_->chosen()) && !ports_->chosen()) {
        setMessage("Pick the focuser's port first: SlopCap doesn't try ports to find it.");
        return;
    }
    setMessage({});
    picked_ = spec;
    emit edited();   // (which focuser: kept for the next start)
    fc_.connectFocuser(spec);
    refresh();
}

void FocuserPane::setFrom(const Settings& s) {
    const QSignalBlocker b1(server_), b2(auto_), b3(backlash_), b4(approach_);
    if (server_->text().trimmed() != s.indiServer) server_->setText(s.indiServer);
    if (listedServer_ != s.indiServer) setChoices(looked_);   // (the INDI line names the server)
    picked_ = s.focuserSpec;
    auto_->setChecked(s.focuserAutoConnect);
    backlash_->setValue(s.backlash);
    approach_->setCurrentIndex(s.approachOutward ? 0 : 1);
    put(umStep_, s.micronsPerStep);
    if (!fc_.linked()) choose(s.focuserSpec);
    refresh();
}

void FocuserPane::writeTo(Settings& s) const {
    s.indiServer = server_->text().trimmed();
    s.focuserAutoConnect = auto_->isChecked();
    s.backlash = backlash_->value();
    s.approachOutward = approach_->currentIndex() == 0;
    s.micronsPerStep = read(umStep_, s.micronsPerStep);
    // which focuser: one of SlopCap's own by its name; anything else is an INDI server's (a typed address names it)
    const QString spec = picked_.trimmed();   // (picked, or connected: not what is being typed into the box)
    if (spec.isEmpty()) return;
    if (isFocuserDriverSpec(spec.toStdString()) || (!spec.contains(':') && spec != "indi")) {
        s.focuserSpec = spec;
    } else {
        s.focuserSpec = "indi";
        if (spec.startsWith("indi:")) s.indiServer = spec.mid(5).trimmed();
        else if (spec != "indi") s.indiServer = spec;
    }
}

void FocuserPane::setSampleInterval(int ms) { sampleTimer_->start(ms); }

void FocuserPane::sample() {
    auto& f = fc_.focuser();
    const QString device = f.ready() ? f.device() + "/" + f.spec() : QString();
    if (device != sampled_) graph_->clear();   // its focuser is gone, or this is another one
    sampled_ = device;
    if (const auto t = f.temperature()) graph_->add(*t);
    refresh();
}

void FocuserPane::showOwn() {
    const auto own = fc_.focuser().ownSettings();
    ownBox_->setVisible(own.has_value());
    if (!own) return;
    const QSignalBlocker b1(maxStep_), b2(reverse_), b3(beep_), b4(ownBacklash_);
    maxStep_->setMaximum(own->maxStepLimit > 0 ? own->maxStepLimit : 10'000'000);
    maxStep_->setValue(own->maxStep);
    reverse_->setChecked(own->reverse);
    beep_->setChecked(own->beep);
    ownBacklash_->setValue(own->backlash);
    refresh();
}

void FocuserPane::refresh() {
    auto& f = fc_.focuser();
    const bool linked = fc_.linked(), ready = f.ready();
    const auto t = f.temperature();
    temperature_->setText(t ? QString("%1 °C").arg(*t, 0, 'f', 1) : kDash);
    graph_->setEmptyText(!ready ? "No focuser connected" : "No temperature reported");
    box_->setEnabled(!linked);
    ports_->setEnabled(!linked);
    connect_->setText(linked ? "Disconnect" : "Connect");
    connect_->setToolTip(!linked ? QString() : f.builtIn() ? "Let go of the focuser, so another program can use it" : "Leave the INDI server (INDI's mount goes with it)");
    if (linked) choose(fc_.spec());
    if (ready && message_->isVisible() && message_->text().startsWith("The INDI server")) setMessage({});

    const auto facts = f.facts();
    const auto own = f.ownSettings();
    const QLocale en(QLocale::English);
    auto text = [&](const std::string& s) { return ready && !s.empty() ? QString::fromStdString(s) : kDash; };
    CameraFacts rows;
    rows.emplace_back("State", ready ? (f.moving() ? QString("Moving to %1").arg(en.toString(f.target())) : QString("Idle"))
                               : linked ? QString("INDI connected · no focuser yet")
                                        : QString("Not connected"));
    rows.emplace_back("Name", text(facts.model));
    rows.emplace_back("Maker", text(facts.maker));
    rows.emplace_back("Serial", text(facts.serial));
    rows.emplace_back("Position", ready ? en.toString(f.position()) : kDash);
    rows.emplace_back("Range", ready && f.maxPosition() > 0 ? QString("0 – %1").arg(en.toString(f.maxPosition())) : kDash);
    rows.emplace_back("Temperature", t ? temperature_->text() : kDash);
    rows.emplace_back("Own backlash", own ? QString("%1 steps").arg(own->backlash) : kDash);
    rows.emplace_back("Reversed", own ? QString(own->reverse ? "yes" : "no") : kDash);
    rows.emplace_back("Firmware", text(facts.firmware));
    rows.emplace_back("SDK", text(facts.sdk));
    facts_->setFacts(rows);
}

// ---------------------------------------------------------------- OptionsPane

OptionsPane::OptionsPane(QWidget* parent) : QWidget(parent) {
    open_ = [](const QUrl& url) { return QDesktopServices::openUrl(url); };
    const auto cols = columns(this, 3);
    auto* v = cols[0];
    v->addWidget(theme::section("Optics"));
    fRatio_ = number(0, 100, 1, {});
    fRatio_->setSpecialValueText("unknown");
    fRatio_->setPrefix("f/");
    field(v, "Focal ratio", fRatio_);
    focalLength_ = number(0, 50000, 0, " mm");
    focalLength_->setSingleStep(100);
    focalLength_->setSpecialValueText("unknown");
    field(v, "Focal length", focalLength_);
    note(v, "Focal ratio, with the focuser's step size (Focuser): the critical focus zone on the focus sweep. Focal length "
            "(effective, with any Barlow): the image scale, so the automatic target can check the target's size, and how long a "
            "recording may be before the planet's turning smears it.");
    v->addSpacing(12);
    v->addWidget(new CataloguesBox);   // (the optional downloads: the stars of the Sky page)
    v->addSpacing(8);
    v->addWidget(new SolveCatalogueBox);   // (and plate solving's)
    v->addSpacing(8);
    v->addWidget(new GaiaTilesBox);        // (for narrow fields)

    v->addStretch(1);

    // The site: what is above the horizon and when (the automatic target, the Tonight page, a go-to that is refused
    // below the horizon), and what SlopCap's own mount drivers tell the mount.
    v = cols[1];
    v->addWidget(theme::section("Site"));
    site_ = new QComboBox;
    site_->setPlaceholderText("No saved sites yet");
    site_->setToolTip("The sites saved under a name: picking one makes it the site");
    field(v, "Saved site", site_);
    auto coordinate = [](double limit, const QString& suffix) {
        auto* b = number(-limit - 1, limit, 4, suffix);   // the extra step below the range means "unknown"
        b->setSpecialValueText("unknown");
        b->setValue(-limit - 1);
        return b;
    };
    latitude_ = coordinate(90, "° N");
    longitude_ = coordinate(180, "° E");
    field(v, "Latitude", latitude_);
    field(v, "Longitude", longitude_);
    note(v, "South and west are negative. With the time, it says what is above the horizon and when. It counts once both are "
            "given.");
    siteName_ = new QLineEdit;
    siteName_->setPlaceholderText("Garden, dark-sky field, ...");
    siteName_->setMaxLength(60);
    field(v, "Site name", siteName_);
    auto* buttons = new QHBoxLayout;
    buttons->setSpacing(8);
    save_ = theme::button("Save site");
    save_->setToolTip("Keep these coordinates under this name (a name there is already: that site is changed)");
    remove_ = theme::button("Remove");
    remove_->setToolTip("Forget the saved site picked above (the coordinates stay as they are)");
    buttons->addWidget(save_);
    buttons->addWidget(remove_);
    buttons->addStretch(1);
    v->addLayout(buttons);
    message_ = theme::label("", "dim");
    message_->setWordWrap(true);
    message_->setAccessibleName("Site message");
    message_->hide();
    v->addWidget(message_);
    v->addStretch(1);

    // Where the numbers come from: a map knows them for every spot.
    v = cols[2];
    v->addWidget(theme::section("Find it on a map"));
    auto* openMap = theme::button("Open Google Maps");
    openMap->setToolTip("Opens the map in your browser. Nothing about you or this site is sent by SlopCap.");
    v->addWidget(openMap);
    note(v, "On the map, right-click your observing spot and click the coordinates at the top of the menu: that copies them. "
            "Come back to this page and they are offered here. A map page's address works as well.");
    found_ = theme::card();
    found_->setProperty("role", "note");
    {
        auto* h = new QHBoxLayout(found_);
        h->setContentsMargins(10, 8, 10, 8);
        h->setSpacing(8);
        foundText_ = theme::label("", "mono");
        foundText_->setWordWrap(true);
        foundText_->setAccessibleName("Coordinates on the clipboard");
        h->addWidget(foundText_, 1);
        auto* use = theme::button("Use these", "accent");
        connect(use, &QPushButton::clicked, this, [this] {
            if (!onClipboard_) return;
            takeSite(QString("%1, %2").arg(onClipboard_->latitude, 0, 'f', 6).arg(onClipboard_->longitude, 0, 'f', 6));
        });
        h->addWidget(use);
    }
    found_->hide();
    v->addWidget(found_);
    paste_ = new QLineEdit;
    paste_->setPlaceholderText("40.7128, -74.0060   or a map's address");
    paste_->setClearButtonEnabled(true);
    field(v, "Coordinates or a map address", paste_);
    showOnMap_ = theme::button("Show this site on the map");
    showOnMap_->setToolTip("Opens the map in your browser at these coordinates, to check they are where you observe from");
    v->addWidget(showOnMap_);
    v->addStretch(1);

    for (auto* b : {fRatio_, focalLength_, latitude_, longitude_}) connect(b, &QDoubleSpinBox::valueChanged, this, &OptionsPane::edited);
    connect(site_, &QComboBox::activated, this, [this](int line) {
        if (line < 0 || line >= sites_.size()) return;
        put(latitude_, sites_[line].latitude);
        put(longitude_, sites_[line].longitude);
        say({});
        emit edited();
    });
    connect(save_, &QPushButton::clicked, this, &OptionsPane::saveSite);
    connect(siteName_, &QLineEdit::returnPressed, this, &OptionsPane::saveSite);
    connect(remove_, &QPushButton::clicked, this, &OptionsPane::removeSite);
    connect(openMap, &QPushButton::clicked, this, [this] {
        if (!open_(mapUrl())) say("The browser didn't open. The map is at google.com/maps.", true);
    });
    connect(showOnMap_, &QPushButton::clicked, this, [this] {
        if (latitude_->value() < -90 || longitude_->value() < -180) return;
        if (!open_(mapUrl(latitude_->value(), longitude_->value()))) say("The browser didn't open.", true);
    });
    // (taken when it is finished: Enter, or leaving the field; what was refused is not refused again at every look away)
    connect(paste_, &QLineEdit::editingFinished, this, [this] {
        const QString text = paste_->text();
        if (text.trimmed().isEmpty() || text == refused_) return;
        if (takeSite(text)) paste_->clear();
        else refused_ = text;
    });
    // What was copied on the map is offered when the user is back: the clipboard changed, or the window is in front again.
    connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this, &OptionsPane::lookAtClipboard);
    connect(qGuiApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
        if (state == Qt::ApplicationActive) lookAtClipboard();
    });
    showSites();
}

void OptionsPane::showEvent(QShowEvent* e) {
    QWidget::showEvent(e);
    lookAtClipboard();
}

void OptionsPane::say(const QString& text, bool wrong) {
    message_->setText(text);
    message_->setVisible(!text.isEmpty());
    theme::setStyleIfChanged(message_, wrong ? QString("color: %1;").arg(theme::kRecText.name()) : QString());
}

QString OptionsPane::siteMessage() const { return message_->isHidden() ? QString() : message_->text(); }

void OptionsPane::showSites() {
    const bool given = latitude_->value() >= -90 && longitude_->value() >= -180;
    const int at = given ? siteAt(sites_, latitude_->value(), longitude_->value()) : -1;
    {
        const QSignalBlocker block(site_);
        site_->clear();
        for (const auto& s : sites_) site_->addItem(QString("%1  ·  %2").arg(s.name, coordinatesText(s.latitude, s.longitude)));
        site_->setPlaceholderText(sites_.isEmpty() ? "No saved sites yet" : given ? "Not one of the saved sites" : "Pick a saved site");
        site_->setCurrentIndex(at);
    }
    site_->setEnabled(!sites_.isEmpty());
    remove_->setEnabled(at >= 0);
    showOnMap_->setEnabled(given);
    // the name goes with the site picked; one being typed for a site not saved yet is left alone
    if (at >= 0 && !siteName_->hasFocus()) siteName_->setText(sites_[at].name);
    else if (at < 0 && siteNamed(sites_, siteName_->text()) >= 0 && !siteName_->hasFocus()) siteName_->clear();
}

void OptionsPane::saveSite() {
    const QString name = siteName_->text().simplified();
    if (latitude_->value() < -90 || longitude_->value() < -180) return say("Give the latitude and the longitude first.", true);
    if (name.isEmpty()) return say("Give the site a name to save it under.", true);
    const SavedSite site{name, latitude_->value(), longitude_->value()};
    const int had = siteNamed(sites_, name);
    if (had >= 0) sites_[had] = site;
    else sites_.append(site);
    siteName_->setText(name);
    siteName_->clearFocus();
    say(had >= 0 ? QString("%1 is now at %2.").arg(name, coordinatesText(site.latitude, site.longitude)) : QString("Saved as %1.").arg(name));
    showSites();
    emit edited();
}

void OptionsPane::removeSite() {
    const int at = site_->currentIndex();
    if (at < 0 || at >= sites_.size()) return;
    const QString name = sites_[at].name;
    sites_.removeAt(at);
    siteName_->clear();
    say(QString("%1 is no longer saved. The coordinates are as they were.").arg(name));
    showSites();
    emit edited();
}

bool OptionsPane::takeSite(const QString& text) {
    QString why;
    const auto c = coordinatesIn(text, &why);
    if (!c) {
        say(!why.isEmpty() ? why
            : text.trimmed().isEmpty() ? QString("Nothing to read: write the coordinates as 40.7128, -74.0060, or paste a map page's address.")
                                       : QString("No coordinates in that. Write them as 40.7128, -74.0060 (latitude first), or paste a map page's address."),
            true);
        return false;
    }
    put(latitude_, c->latitude);
    put(longitude_, c->longitude);
    const int at = siteAt(sites_, latitude_->value(), longitude_->value());
    say(at >= 0 ? QString("The site is %1: %2.").arg(sites_[at].name, coordinatesText(c->latitude, c->longitude))
                : QString("The site is now %1. Give it a name and press Save site to keep it.").arg(coordinatesText(c->latitude, c->longitude)));
    showSites();
    lookAtClipboard();
    emit edited();
    return true;
}

void OptionsPane::lookAtClipboard() {
    if (!isVisible()) return;
    onClipboard_ = coordinatesIn(QGuiApplication::clipboard()->text());
    // (what is the site already is not offered again)
    const bool same = onClipboard_ && std::abs(onClipboard_->latitude - latitude_->value()) < 5e-5 &&
                      std::abs(onClipboard_->longitude - longitude_->value()) < 5e-5;
    if (onClipboard_ && !same) foundText_->setText("Copied: " + coordinatesText(onClipboard_->latitude, onClipboard_->longitude));
    found_->setVisible(onClipboard_ && !same);
}

void OptionsPane::setFrom(const Settings& s) {
    put(fRatio_, s.focalRatio);
    put(focalLength_, s.focalLengthMm);
    // A site with one coordinate given is no site yet: the one typed stays in its box while the other is filled in.
    if (s.latitude && s.longitude) {
        put(latitude_, *s.latitude);
        put(longitude_, *s.longitude);
    } else if (latitude_->value() >= -90 && longitude_->value() >= -180) {
        put(latitude_, -91);
        put(longitude_, -181);
    }
    sites_ = s.sites;
    showSites();
    lookAtClipboard();
}

void OptionsPane::writeTo(Settings& s) const {
    s.focalRatio = read(fRatio_, s.focalRatio);
    s.focalLengthMm = read(focalLength_, s.focalLengthMm);
    const bool given = latitude_->value() >= -90 && longitude_->value() >= -180;
    const double was[2] = {s.latitude.value_or(-91), s.longitude.value_or(-181)};
    s.latitude.reset();
    s.longitude.reset();
    if (given) s.latitude = read(latitude_, was[0]), s.longitude = read(longitude_, was[1]);
    s.sites = sites_;
}

}  // namespace slopcap::app
