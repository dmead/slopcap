// Two of the rail's panes (app/device_rail.hpp), where what used to be one settings dialog now lives by subject, each
// a page the width of the window with a column per subject:
//   FocuserPane   laid out as one of the Cameras page's areas: which focuser (a box, picked from and never typed
//                 into: the ones plugged into this computer, the INDI server's, each maker of serial focusers, which
//                 then is given its port under the box, and a simulated one; app/device_box.hpp), refresh, Connect /
//                 Disconnect, and why one didn't open; its facts; SlopCap's settings for it (the INDI server, connect
//                 at start, backlash, final approach, step size) and the settings kept in the focuser itself (an
//                 EAF's); and its temperature probe over the last hour (sampled every few seconds while the focuser
//                 is connected, the page open or not)
//   OptionsPane   what belongs to no one device: the optics (focal ratio, focal length) and the site: its latitude
//                 and longitude, the sites saved under a name to switch between, and the way to find the numbers:
//                 a button opens a map in the browser, and coordinates copied there (or a map page's address) are
//                 offered when the user comes back, or can be pasted into a field (app/site.hpp reads them)
// (which mount is the Mount pane's, app/mount_pane.hpp). A pane has no OK or Cancel: a change counts when it is made
// (a typed field when it's finished, so a half-typed server isn't connected to). The pane says edited(); the window
// reads its fields into its Settings with writeTo(), applies and saves them, and setFrom() shows what is in force.
#pragma once

#include "app/device_box.hpp"
#include "app/settings.hpp"

#include <QUrl>
#include <QWidget>

#include <functional>
#include <optional>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QTimer;

namespace slopcap::app {

class FocusController;
class FactsGrid;
class TemperatureGraph;

class FocuserPane : public QWidget {
    Q_OBJECT
public:
    explicit FocuserPane(FocusController& fc, QWidget* parent = nullptr);
    void setFrom(const Settings& s);
    void writeTo(Settings& s) const;
    void refreshList();                    ///< look for focusers again: what the box lists
    QString chosen() const;                ///< the focuser in the boxes, as --focuser takes it ("" none)
    void choose(const QString& spec);      ///< into the boxes: its line in the list (a serial one: its kind and port)
    PortPicker* ports() const { return ports_; }   ///< a serial focuser's port, speed and address
    QString message() const;               ///< what went wrong, as shown under the box ("" nothing)
    QString fact(const QString& name) const;   ///< (tests) a fact's value as shown
    DeviceBox* box() const { return box_; }
    QPushButton* connectButton() const { return connect_; }
    QPushButton* againButton() const { return again_; }
    TemperatureGraph* graph() const { return graph_; }
    void setSampleInterval(int ms);        ///< (tests) how often the probe's temperature goes into the graph

signals:
    void edited();

private:
    void setChoices(bool look);            ///< the box's lines; `look`: ask the SDKs what is plugged in
    void showPorts();                      ///< the port's row, while a serial kind is chosen
    void pickedNow();                      ///< the user picked a focuser, or a serial one's port
    void setMessage(const QString& text);
    void connectOrDisconnect();
    void refresh();                        ///< the connection, the facts, the button
    void showOwn();                        ///< the focuser's own settings, as it has them
    void sample();                         ///< the probe's temperature now, into the graph; a focuser gone or another one: a new graph
    FocusController& fc_;
    DeviceBox* box_ = nullptr;
    QWidget* portRow_ = nullptr;
    PortPicker* ports_ = nullptr;
    QPushButton* again_ = nullptr;
    QPushButton* connect_ = nullptr;
    QLabel* message_ = nullptr;
    FactsGrid* facts_ = nullptr;
    QString picked_;                       ///< the focuser picked from the list or connected: the one kept between runs
    bool looked_ = false;                  ///< the list has what is plugged in (it was looked for)
    QString listedServer_;                 ///< the INDI server the list's line names
    QLineEdit* server_ = nullptr;
    QCheckBox* auto_ = nullptr;
    QSpinBox* backlash_ = nullptr;
    QComboBox* approach_ = nullptr;
    QDoubleSpinBox* umStep_ = nullptr;
    QWidget* ownBox_ = nullptr;            ///< the focuser's own settings: shown for a focuser that has them
    QSpinBox* maxStep_ = nullptr;
    QCheckBox* reverse_ = nullptr;
    QCheckBox* beep_ = nullptr;
    QSpinBox* ownBacklash_ = nullptr;
    TemperatureGraph* graph_ = nullptr;
    QLabel* temperature_ = nullptr;
    QTimer* sampleTimer_ = nullptr;
    QString sampled_;                      ///< the focuser the graph's values are from
};

class OptionsPane : public QWidget {
    Q_OBJECT
public:
    explicit OptionsPane(QWidget* parent = nullptr);
    void setFrom(const Settings& s);
    void writeTo(Settings& s) const;
    /// The site from a piece of text (coordinates as written, or a map page's address): into the boxes, and said
    /// under the field; false, with why, when there are none in it.
    bool takeSite(const QString& text);
    QString siteMessage() const;   ///< what the Site column last said ("" nothing)
    /// (tests) what opens a map; the user's browser unless told otherwise.
    void setOpener(std::function<bool(const QUrl&)> open) { open_ = std::move(open); }

signals:
    void edited();

protected:
    void showEvent(QShowEvent* e) override;

private:
    void showSites();              ///< the saved sites' box: its lines, and the one the coordinates are
    void saveSite();
    void removeSite();
    void lookAtClipboard();        ///< coordinates on the clipboard: offered, while the page shows
    void say(const QString& text, bool wrong = false);
    QDoubleSpinBox* fRatio_ = nullptr;
    QDoubleSpinBox* focalLength_ = nullptr;
    QDoubleSpinBox* latitude_ = nullptr;
    QDoubleSpinBox* longitude_ = nullptr;
    QComboBox* site_ = nullptr;
    QLineEdit* siteName_ = nullptr;
    QPushButton* save_ = nullptr;
    QPushButton* remove_ = nullptr;
    QLabel* message_ = nullptr;
    QPushButton* showOnMap_ = nullptr;
    QWidget* found_ = nullptr;     ///< the line that offers what is on the clipboard
    QLabel* foundText_ = nullptr;
    QLineEdit* paste_ = nullptr;
    QString refused_;              ///< what the field held when it was last found to be no place
    QList<SavedSite> sites_;
    std::optional<Coordinates> onClipboard_;
    std::function<bool(const QUrl&)> open_;
};

}  // namespace slopcap::app
