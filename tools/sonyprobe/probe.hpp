// slopcap-sonyprobe's checks on one camera, apart from its command line (main.cpp) so the tests can run them against
// the fake camera. Each check is timed and recorded, and carries on past what fails where it can.
#pragma once

#include "camera/ptp.hpp"

#include <chrono>
#include <ostream>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

// (The JSON value, the transaction trace and the small helpers below are any camera probe's: tools/nikonprobe uses
// them too.)
namespace sonyprobe {

/// A JSON value, built up as the probe goes.
class Json {
public:
    Json() = default;
    Json(bool v) : kind_(Kind::Bool), b_(v) {}
    template <class T>
        requires(std::is_arithmetic_v<T> && !std::is_same_v<T, bool>)
    Json(T v) : kind_(Kind::Number), n_(static_cast<double>(v)) {}
    Json(const char* s) : kind_(Kind::String), s_(s) {}
    Json(std::string s) : kind_(Kind::String), s_(std::move(s)) {}
    static Json array();
    static Json object();
    Json& operator[](const std::string& key);   ///< an object's member, added on first use
    void push(Json v);                          ///< onto an array
    bool isTrue() const { return kind_ == Kind::Bool && b_; }
    std::string dump(int indent = 0) const;

private:
    enum class Kind { Null, Bool, Number, String, Array, Object };
    Kind kind_ = Kind::Null;
    bool b_ = false;
    double n_ = 0;
    std::string s_;
    std::vector<Json> a_;
    std::vector<std::pair<std::string, Json>> o_;
};

std::string hex4(uint32_t v);   ///< "0x9201"
Json codes(const std::vector<uint16_t>& v);          ///< a list of codes, each as hex4 has it
std::string hexBytes(const std::vector<uint8_t>& d); ///< "0a1b2c..."
std::string kb(std::size_t bytes);                   ///< "6.1 MB", "48 KB"
/// "JPEG, 6.1 MB, 6000 x 4000, DSC01234.JPG": an ObjectInfo dataset in a line.
std::string objectSummary(const std::vector<uint8_t>& objectInfo);

/// Every transaction through it, timed, into the report: where a camera got stuck shows in the last ones.
class Tracer final : public slopcap::ptp::Transport {
public:
    explicit Tracer(slopcap::ptp::Transport& t) : t_(t) {}
    slopcap::ptp::Response transact(uint16_t op, std::span<const uint32_t> params, slopcap::ptp::Data phase, std::span<const uint8_t> out,
                                    std::vector<uint8_t>* in) override;
    std::string kind() const override { return t_.kind(); }
    std::vector<slopcap::ptp::Event> events() const override { return t_.events(); }
    bool recover(std::string* how = nullptr) override { return t_.recover(how); }
    Json take() { return std::move(trace_); }

private:
    void add(Json e);
    slopcap::ptp::Transport& t_;
    std::chrono::steady_clock::time_point t0_ = std::chrono::steady_clock::now();
    Json trace_ = Json::array();
    int count_ = 0;
};

struct Options {
    bool shot = true;         ///< take pictures
    int shots = 1;
    bool setTest = true;      ///< change the shutter speed and ISO one notch and back
    int liveFrames = 10;      ///< live view frames to time
    bool keepSerial = false;  ///< the camera's serial number in the report
};

/// A file to write next to the report: its name's ending ("shot1.jpg") and contents.
struct File {
    std::string suffix;
    std::vector<uint8_t> data;
};

/// Every check on the camera behind `t`: progress lines to `log` as they happen, files (pictures) into `files`.
/// Returns the report's "camera" object.
Json run(slopcap::ptp::Transport& t, const Options& o, std::ostream& log, std::vector<File>& files);

}  // namespace sonyprobe
