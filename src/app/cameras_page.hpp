// The rail's Cameras page (app/device_rail.hpp): two areas, one above the other and laid out alike, for the camera the
// Capture tab runs and for the optional second one Binocular mode stacks with it. An area has
//   a top row    which camera: a box listing every camera that is plugged in, picked from and never typed into
//                (app/device_box.hpp; a recording to replay is its last line), a refresh button, and Connect /
//                Disconnect; under it, in plain words, why a camera could not be opened
//   the facts    what the camera is and what it is doing, read-only: a grid of names and values, the live ones (state,
//                frame rate, temperature) brought up to date about once a second while the page shows
//   settings     every control the camera has, as number boxes several to a row
//   temperature  the sensor's over the last hour, with the cooler's power where the camera has one (MainWindow samples
//                both cameras every few seconds while they are connected, the page open or not)
// The areas only show and ask: MainWindow fills the first from its camera and BinocularPanel's camera fills the second.
#pragma once

#include "camera/camera.hpp"

#include <QString>
#include "app/device_box.hpp"

#include <QWidget>

#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

class QComboBox;
class QDoubleSpinBox;
class QGridLayout;
class QLabel;
class QPushButton;
class QScrollArea;

namespace slopcap {
class CaptureSession;
}

namespace slopcap::app {

/// Where a camera's settings are kept between runs ("cameras/<this>/..."), whichever of the two it is.
QString cameraSettingsKey(const CameraInfo& info);
/// A camera's name as --camera takes it, in one spelling: "asi" and "asi:0" are the same camera.
QString cameraSpecKey(const QString& spec);
/// The same camera of one of the makers' (a recording can be replayed twice over, a camera opened once).
bool sameCamera(const QString& a, const QString& b);
/// "Could not open ...", with the hint that another program may have a real camera.
QString cameraOpenError(const QString& spec, const QString& why);

/// What a camera says now and then about itself (its temperature, its cooler): the controls it only reports. Read on
/// the capture thread while the camera streams (a camera takes calls from one thread), on the caller's while it doesn't.
struct CameraReadings {
    std::mutex mutex;
    std::map<std::string, double> values;
};
void readCamera(ICamera& camera, CaptureSession* session, const std::vector<ControlInfo>& controls, const std::shared_ptr<CameraReadings>& into);

/// A camera's sensor temperature, degrees C, from its controls' values; nullopt: it reports none.
std::optional<double> cameraTemperature(const CameraInfo& info, const std::map<std::string, double>& values);
/// Its cooler's power, percent of full; nullopt: it has no cooler that says.
std::optional<double> coolerPercent(const std::vector<ControlInfo>& controls, const std::map<std::string, double>& values);

/// What changes while a camera runs, for its facts.
struct CameraNow {
    QString state;                          ///< "Not connected", "Previewing", "Recording", ...
    std::optional<Roi> roi;
    int bitDepth = 0;
    std::optional<double> fps;              ///< as delivered
    QString dropped;                        ///< "0", "12 (camera 12, disk 0)"; empty: not known
    std::map<std::string, double> values;   ///< the controls' values, the reported ones among them
};
using CameraFacts = std::vector<std::pair<QString, QString>>;
/// The facts grid's rows, always the same names in the same order; what a camera doesn't say is a dash. No camera
/// (nullptr): the state, and dashes.
CameraFacts cameraFacts(const CameraInfo* info, const std::vector<ControlInfo>& controls, const CameraNow& now);

/// A camera's writable controls as number boxes, a few name-and-box pairs to a row.
class TemperatureGraph;

/// Names and their values, read-only, in two columns: the first half of the rows at the left, the rest at the right.
/// The names are laid out once; after that only the values that changed are written.
class FactsGrid : public QWidget {
    Q_OBJECT
public:
    explicit FactsGrid(QWidget* parent = nullptr);
    void setFacts(const CameraFacts& facts);
    QString fact(const QString& name) const;   ///< a fact's value as shown ("" if it has no such name)

private:
    QGridLayout* grid_ = nullptr;
    std::vector<std::pair<QString, QLabel*>> shown_;
};

class ControlsGrid : public QWidget {
    Q_OBJECT
public:
    explicit ControlsGrid(int pairsPerRow = 3, QWidget* parent = nullptr);
    void set(const std::vector<ControlInfo>& controls, const std::function<std::optional<double>(const std::string&)>& value);
    void clear();
    const std::map<std::string, QDoubleSpinBox*>& boxes() const { return boxes_; }

signals:
    void changed(const std::string& name, double value);

private:
    int pairs_;
    QGridLayout* grid_ = nullptr;
    std::map<std::string, QDoubleSpinBox*> boxes_;
};

class CameraArea : public QWidget {
    Q_OBJECT
public:
    struct Choice {
        QString spec;             ///< as --camera takes it; empty: a line that only says something ("ZWO SDK not found")
        QString text;
        bool selectable = true;   ///< false: the other area's camera
    };

    /// `replay`: the box also offers "Replay a recording…".
    CameraArea(const QString& role, bool replay, QWidget* parent = nullptr);

    void setChoices(const std::vector<Choice>& choices);   ///< what is chosen stays
    void choose(const QString& spec);                      ///< into the box: its line in the list, else a line of its own
    QString chosen() const;                                ///< the camera in the box, as --camera takes it ("" none)
    void setConnected(bool connected, const QString& button = {});   ///< connected: the box is locked, the button disconnects
    void setMessage(const QString& text);                  ///< what went wrong (empty: nothing), until the next try
    QString message() const;
    void setFacts(const CameraFacts& facts);
    QString fact(const QString& name) const;               ///< (tests) a fact's value as shown
    void setSettingsNote(const QString& text);             ///< under Settings, e.g. while there is no camera

    DeviceBox* box() const { return box_; }
    QPushButton* connectButton() const { return connect_; }
    QPushButton* againButton() const { return again_; }
    ControlsGrid* controls() const { return controls_; }
    TemperatureGraph* graph() const { return graph_; }   ///< the sensor's temperature over time

signals:
    void connectClicked();     ///< Connect, or Disconnect
    void lookAgainClicked();
    void replayChosen();

private:
    bool replay_;
    QString before_;           ///< what the box held before "Replay a recording…" was picked from it
    DeviceBox* box_ = nullptr;
    QPushButton* again_ = nullptr;
    QPushButton* connect_ = nullptr;
    QLabel* message_ = nullptr;
    FactsGrid* facts_ = nullptr;
    ControlsGrid* controls_ = nullptr;
    QLabel* settingsNote_ = nullptr;
    TemperatureGraph* graph_ = nullptr;
};

class CamerasPage : public QWidget {
    Q_OBJECT
public:
    explicit CamerasPage(QWidget* parent = nullptr);
    CameraArea* first() const { return first_; }     ///< camera 1: the Capture tab's
    CameraArea* second() const { return second_; }   ///< camera 2: Binocular mode's, optional
    QScrollArea* scroll() const { return scroll_; }  ///< (both areas fit without it in a window of the usual size)

private:
    CameraArea* first_ = nullptr;
    CameraArea* second_ = nullptr;
    QScrollArea* scroll_ = nullptr;
};

}  // namespace slopcap::app
