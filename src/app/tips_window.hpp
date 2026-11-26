// What each screen is for and how to work it, in a window of its own: the paragraphs and numbered steps that used to
// sit at the top of the Collimate, ADC and Binocular columns, where they took the room the controls need once they
// have been read. The window opens when SlopCap starts, until "Don't show again" is ticked; each of those screens
// keeps a "How this works" button that opens it at its own part.
#pragma once

#include <QDialog>

#include <map>
#include <vector>

class QCheckBox;
class QScrollArea;

namespace slopcap::app {

class TipsWindow : public QDialog {
    Q_OBJECT
public:
    struct Tip {
        const char* screen;                ///< "collimate", "adc", "binocular": MainWindow::showTab's names
        const char* title;
        const char* text;
        std::vector<const char*> steps;    ///< numbered; rich text
    };
    static const std::vector<Tip>& tips();

    /// Whether the window opens at start: true until "Don't show again" was ticked (settings key tips/atStart).
    static bool shownAtStart();

    explicit TipsWindow(QWidget* parent = nullptr);
    /// Show the window with that screen's part in view (a screen without one, or none: from the top).
    void showFor(const QString& screen);
    QCheckBox* dontShowAgain() const { return dont_; }

private:
    QScrollArea* scroll_ = nullptr;
    QCheckBox* dont_ = nullptr;
    std::map<QString, QWidget*> parts_;
};

}  // namespace slopcap::app
