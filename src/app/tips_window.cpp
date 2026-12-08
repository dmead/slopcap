#include "app/tips_window.hpp"

#include "app/theme.hpp"

#include <QCheckBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

namespace slopcap::app {

const std::vector<TipsWindow::Tip>& TipsWindow::tips() {
    static const std::vector<Tip> all = {
        {"collimate", "Collimate · defocused star",
         "Put a bright star in the middle of the frame and defocus until it's a ring with the secondary's shadow inside, "
         "40–100 px across. The goal is the shadow centred in the ring.",
         {"Tick <b>Analyse</b> below.", "Turn the secondary screw that moves the star <b>toward the arrow</b> (the ring's thin side), a little.",
          "<b>Re-centre the star</b> with the mount, then look again.", "Repeat until the offset is under 2 %, then finish at smaller defocus."}},
        {"adc", "ADC · atmospheric dispersion",
         "Low in the sky the air lifts a planet's blue image above its red one: colour fringes top and bottom. An ADC's "
         "two prisms push them back together. Two arrows start at the green image, one to the red and one to the blue; "
         "the goal is both gone.",
         {"Centre the planet and set both ADC levers to <b>zero</b>.",
          "Press <b>Remember uncorrected</b>: the dashed line on the plot is the direction to correct along.",
          "Rotate the ADC in its holder so the levers are <b>level with the horizon</b> (or spread them a little and turn "
          "the ADC until the arrows only shrink).",
          "Spread the levers evenly until the arrows are gone. Too far swaps red and blue over. Check again as the planet "
          "climbs or sinks."}},
        {"binocular", "Live stack · one camera, or two on a binocular",
         "Two cameras on two telescopes side by side, one picture. Each camera's frames are lined up and added as they "
         "arrive; the colour camera gives the colours, a mono camera behind a red or infrared filter adds the fine detail "
         "the seeing leaves it. With one camera, this is its live stack.",
         {}},
    };
    return all;
}

bool TipsWindow::shownAtStart() { return QSettings().value("tips/atStart", true).toBool(); }

TipsWindow::TipsWindow(QWidget* parent) : QDialog(parent) {
    setWindowTitle("How SlopCap's screens work");
    setModal(false);
    resize(460, 560);
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);

    auto* page = new QWidget;
    auto* l = new QVBoxLayout(page);
    l->setContentsMargins(20, 18, 20, 18);
    l->setSpacing(10);
    for (const Tip& tip : tips()) {
        auto* head = theme::section(QString::fromUtf8(tip.title));
        parts_[QString::fromLatin1(tip.screen)] = head;
        l->addWidget(head);
        auto* text = new QLabel(QString::fromUtf8(tip.text));
        text->setWordWrap(true);
        l->addWidget(text);
        int number = 0;
        for (const char* step : tip.steps) {
            auto* row = new QHBoxLayout;
            auto* num = new QLabel(QString::number(++number));
            num->setFixedSize(22, 22);
            num->setAlignment(Qt::AlignCenter);
            num->setStyleSheet(QString("background: %1; color: %2; border-radius: 11px; font-size: 12px; font-weight: 600;")
                                   .arg(theme::kAccentBg.name(), theme::kAccent.name()));
            auto* t = new QLabel(QString::fromUtf8(step));
            t->setWordWrap(true);
            row->addWidget(num, 0, Qt::AlignTop);
            row->addWidget(t, 1);
            l->addLayout(row);
        }
        l->addSpacing(12);
    }
    l->addStretch(1);
    scroll_ = new QScrollArea;
    scroll_->setWidgetResizable(true);
    scroll_->setFrameShape(QFrame::NoFrame);
    scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll_->setWidget(page);
    v->addWidget(scroll_, 1);

    auto* foot = new QHBoxLayout;
    foot->setContentsMargins(20, 12, 20, 14);
    dont_ = new QCheckBox("Don't show again");
    dont_->setToolTip("Not when SlopCap starts. \"How this works\" on a screen still opens this window");
    dont_->setChecked(!shownAtStart());
    connect(dont_, &QCheckBox::toggled, this, [](bool on) { QSettings().setValue("tips/atStart", !on); });
    auto* close = theme::button("Close", "accent");
    close->setDefault(true);
    connect(close, &QPushButton::clicked, this, &QDialog::close);
    foot->addWidget(dont_, 1);
    foot->addWidget(close);
    v->addLayout(foot);
}

void TipsWindow::showFor(const QString& screen) {
    dont_->setChecked(!shownAtStart());
    show();
    raise();
    activateWindow();
    const auto part = parts_.find(screen.toLower());
    QWidget* to = part == parts_.end() ? nullptr : part->second;
    // once it is laid out: the part's heading at the top of what shows
    QTimer::singleShot(0, this, [this, to] { scroll_->verticalScrollBar()->setValue(to ? std::max(0, to->y() - 18) : 0); });
}

}  // namespace slopcap::app
