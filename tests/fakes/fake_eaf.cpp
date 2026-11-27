// A fake of ZWO's focuser SDK (see fake_eaf.hpp).
#include "fakes/fake_eaf.hpp"

#include <libasi/EAF_focuser.h>

#include <cmath>
#include <cstring>

namespace fake {

Eaf& eaf() {
    static Eaf e;
    return e;
}

int EafDevice::position() {
    const auto now = std::chrono::steady_clock::now();
    const double can = std::chrono::duration<double>(now - seen).count() * stepsPerSecond;
    seen = now;
    const double left = target - at;
    at = std::abs(left) <= can ? target : at + (left > 0 ? can : -can);
    return static_cast<int>(std::lround(at));
}

}  // namespace fake

using fake::eaf;

namespace {

constexpr int kFirstId = 5;   // ids aren't indexes

fake::EafDevice* device(int id) {
    const int i = id - kFirstId;
    return i >= 0 && i < static_cast<int>(eaf().devices.size()) ? &eaf().devices[static_cast<std::size_t>(i)] : nullptr;
}

/// What every call on an open focuser checks first; EAF_SUCCESS: carry on.
EAF_ERROR_CODE usable(const char* function, int id, fake::EafDevice*& d) {
    d = device(id);
    if (!d) return EAF_ERROR_INVALID_ID;
    if (const auto f = eaf().fail.find(function); f != eaf().fail.end()) return static_cast<EAF_ERROR_CODE>(f->second);
    if (!d->open) return EAF_ERROR_CLOSED;
    if (d->removed) return EAF_ERROR_REMOVED;
    if (d->errorState) return EAF_ERROR_ERROR_STATE;
    return EAF_SUCCESS;
}

}  // namespace

extern "C" {

int EAFGetNum() { return static_cast<int>(eaf().devices.size()); }

EAF_ERROR_CODE EAFGetID(int index, int* id) {
    if (index < 0 || index >= static_cast<int>(eaf().devices.size())) return EAF_ERROR_INVALID_INDEX;
    *id = index + kFirstId;
    return EAF_SUCCESS;
}

EAF_ERROR_CODE EAFOpen(int id) {
    auto* d = device(id);
    if (!d) return EAF_ERROR_INVALID_ID;
    if (const auto f = eaf().fail.find("EAFOpen"); f != eaf().fail.end()) return static_cast<EAF_ERROR_CODE>(f->second);
    if (d->removed) return EAF_ERROR_REMOVED;
    if (d->heldElsewhere) return EAF_ERROR_GENERAL_ERROR;
    d->open = true;
    ++d->opens;
    return EAF_SUCCESS;
}

EAF_ERROR_CODE EAFGetProperty(int id, EAF_INFO* info) {
    auto* d = device(id);
    if (!d) return EAF_ERROR_INVALID_ID;
    info->ID = id;
    std::memset(info->Name, 0, sizeof info->Name);
    std::strncpy(info->Name, d->name.c_str(), sizeof info->Name - 1);
    info->MaxStep = d->range;
    return EAF_SUCCESS;
}

EAF_ERROR_CODE EAFMove(int id, int step) {
    fake::EafDevice* d = nullptr;
    if (const auto e = usable("EAFMove", id, d); e != EAF_SUCCESS) return e;
    if (step < 0 || step > d->maxStep) return EAF_ERROR_INVALID_VALUE;
    if (d->refusesWhileMoving && d->moving()) {
        ++d->refusals;
        return EAF_ERROR_MOVING;
    }
    d->position();
    d->target = step;
    d->movedTo.push_back(step);
    return EAF_SUCCESS;
}

EAF_ERROR_CODE EAFStop(int id) {
    fake::EafDevice* d = nullptr;
    if (const auto e = usable("EAFStop", id, d); e != EAF_SUCCESS) return e;
    d->target = d->position();
    d->at = d->target;
    ++d->stops;
    return EAF_SUCCESS;
}

EAF_ERROR_CODE EAFIsMoving(int id, bool* moving, bool* byHand) {
    fake::EafDevice* d = nullptr;
    if (const auto e = usable("EAFIsMoving", id, d); e != EAF_SUCCESS) return e;
    *moving = d->moving();
    *byHand = d->byHand;
    return EAF_SUCCESS;
}

EAF_ERROR_CODE EAFGetPosition(int id, int* step) {
    fake::EafDevice* d = nullptr;
    if (const auto e = usable("EAFGetPosition", id, d); e != EAF_SUCCESS) return e;
    *step = d->position();
    return EAF_SUCCESS;
}

EAF_ERROR_CODE EAFGetTemp(int id, float* temperature) {
    fake::EafDevice* d = nullptr;
    if (const auto e = usable("EAFGetTemp", id, d); e != EAF_SUCCESS) return e;
    if (!d->temperatureOk) {
        *temperature = -273;
        return EAF_ERROR_GENERAL_ERROR;
    }
    *temperature = d->temperature;
    return EAF_SUCCESS;
}

EAF_ERROR_CODE EAFSetBeep(int id, bool on) {
    fake::EafDevice* d = nullptr;
    if (const auto e = usable("EAFSetBeep", id, d); e != EAF_SUCCESS) return e;
    d->beep = on;
    return EAF_SUCCESS;
}

EAF_ERROR_CODE EAFGetBeep(int id, bool* on) {
    fake::EafDevice* d = nullptr;
    if (const auto e = usable("EAFGetBeep", id, d); e != EAF_SUCCESS) return e;
    *on = d->beep;
    return EAF_SUCCESS;
}

EAF_ERROR_CODE EAFSetMaxStep(int id, int value) {
    fake::EafDevice* d = nullptr;
    if (const auto e = usable("EAFSetMaxStep", id, d); e != EAF_SUCCESS) return e;
    if (d->moving()) return EAF_ERROR_MOVING;
    if (value < 1 || value > d->range) return EAF_ERROR_INVALID_VALUE;
    d->maxStep = value;
    return EAF_SUCCESS;
}

EAF_ERROR_CODE EAFGetMaxStep(int id, int* value) {
    fake::EafDevice* d = nullptr;
    if (const auto e = usable("EAFGetMaxStep", id, d); e != EAF_SUCCESS) return e;
    *value = d->maxStep;
    return EAF_SUCCESS;
}

EAF_ERROR_CODE EAFStepRange(int id, int* value) {
    fake::EafDevice* d = nullptr;
    if (const auto e = usable("EAFStepRange", id, d); e != EAF_SUCCESS) return e;
    *value = d->range;
    return EAF_SUCCESS;
}

EAF_ERROR_CODE EAFSetReverse(int id, bool on) {
    fake::EafDevice* d = nullptr;
    if (const auto e = usable("EAFSetReverse", id, d); e != EAF_SUCCESS) return e;
    d->reverse = on;
    return EAF_SUCCESS;
}

EAF_ERROR_CODE EAFGetReverse(int id, bool* on) {
    fake::EafDevice* d = nullptr;
    if (const auto e = usable("EAFGetReverse", id, d); e != EAF_SUCCESS) return e;
    *on = d->reverse;
    return EAF_SUCCESS;
}

EAF_ERROR_CODE EAFSetBacklash(int id, int value) {
    fake::EafDevice* d = nullptr;
    if (const auto e = usable("EAFSetBacklash", id, d); e != EAF_SUCCESS) return e;
    if (value < 0 || value > 255) return EAF_ERROR_INVALID_VALUE;
    d->backlash = value;
    return EAF_SUCCESS;
}

EAF_ERROR_CODE EAFGetBacklash(int id, int* value) {
    fake::EafDevice* d = nullptr;
    if (const auto e = usable("EAFGetBacklash", id, d); e != EAF_SUCCESS) return e;
    *value = d->backlash;
    return EAF_SUCCESS;
}

EAF_ERROR_CODE EAFClose(int id) {
    auto* d = device(id);
    if (!d) return EAF_ERROR_INVALID_ID;
    d->open = false;
    ++d->closes;
    return EAF_SUCCESS;
}

char* EAFGetSDKVersion() {
    static char version[] = "1, 6, 0";
    return version;
}

EAF_ERROR_CODE EAFGetFirmwareVersion(int id, unsigned char* major, unsigned char* minor, unsigned char* build) {
    fake::EafDevice* d = nullptr;
    if (const auto e = usable("EAFGetFirmwareVersion", id, d); e != EAF_SUCCESS) return e;
    *major = d->firmware[0], *minor = d->firmware[1], *build = d->firmware[2];
    return EAF_SUCCESS;
}

EAF_ERROR_CODE EAFGetSerialNumber(int id, EAF_SN* sn) {
    fake::EafDevice* d = nullptr;
    if (const auto e = usable("EAFGetSerialNumber", id, d); e != EAF_SUCCESS) return e;
    for (int i = 0; i < 8; ++i) sn->id[i] = static_cast<unsigned char>(0xe0 + i + (id - kFirstId) * 16);
    return EAF_SUCCESS;
}

}  // extern "C"
