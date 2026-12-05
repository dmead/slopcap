#include "fakes/fake_ptp.hpp"

#include <algorithm>
#include <format>
#include <thread>

namespace fake {

namespace {

class Direct final : public ptp::Transport {
public:
    explicit Direct(PtpCam& c) : c_(c) {}
    ptp::Response transact(uint16_t op, std::span<const uint32_t> params, ptp::Data phase, std::span<const uint8_t> out,
                           std::vector<uint8_t>* in) override {
        if (in) in->clear();
        const auto r = c_.handle(op, params, phase, out, in);
        if (r.code == 0) throw ptp::LinkError("fake: no answer in time");
        return r;
    }
    std::string kind() const override { return "direct"; }
    bool recover(std::string* how = nullptr) override {
        c_.resetPtp();
        if (how) *how = "fake: reset";
        return true;
    }

private:
    PtpCam& c_;
};

}  // namespace

std::unique_ptr<ptp::Transport> directTransport(PtpCam& cam) { return std::make_unique<Direct>(cam); }

// ---------------------------------------------------------------- WPD

ptp::wpd::Values WpdDevice::send(ptp::wpd::Command c, const ptp::wpd::Values& in) {
    using C = ptp::wpd::Command;
    log.push_back(c);
    if (linkFail.contains(c)) throw ptp::LinkError("fake WPD: SendCommand failed");
    ptp::wpd::Values out;
    if (auto it = hresult.find(c); it != hresult.end()) {
        out.hresult = it->second;
        return out;
    }
    auto context = [&]() -> Context* {
        const auto it = contexts_.find(in.context);
        return it == contexts_.end() ? nullptr : &it->second;
    };
    switch (c) {
        case C::VendorOpcodes: out.params = cam_.vendorOps(); break;
        case C::ExecuteNoData: {
            const auto r = cam_.handle(static_cast<uint16_t>(in.opCode.value_or(0)), in.params, ptp::Data::None, {}, nullptr);
            out.responseCode = r.code;
            out.params = r.params;
            break;
        }
        case C::ExecuteRead: {
            Context ctx{static_cast<uint16_t>(in.opCode.value_or(0)), in.params, {}, 0, false, {}};
            ctx.response = cam_.handle(ctx.op, ctx.params, ptp::Data::In, {}, &ctx.data);
            if (ctx.response.code == 0) {   // no answer: the driver times out
                out.hresult = static_cast<int32_t>(0x80070079);
                break;
            }
            out.totalSize = ctx.data.size();
            ctx.data.resize(ctx.data.size() - std::min<std::size_t>(ctx.data.size(), static_cast<std::size_t>(shortBy)));
            out.context = std::format("ctx{}", next_++);
            out.optimalBuffer = optimal_;
            contexts_[out.context] = std::move(ctx);
            break;
        }
        case C::ExecuteWrite: {
            out.context = std::format("ctx{}", next_++);
            contexts_[out.context] = {static_cast<uint16_t>(in.opCode.value_or(0)), in.params, {}, 0, true, {}};
            out.optimalBuffer = optimal_;
            break;
        }
        case C::ReadData: {
            auto* x = context();
            if (!x) {
                out.hresult = static_cast<int32_t>(0x80070057);
                break;
            }
            const std::size_t n = std::min<std::size_t>(in.bytes.value_or(0), x->data.size() - x->at);
            out.data.assign(x->data.begin() + static_cast<std::ptrdiff_t>(x->at), x->data.begin() + static_cast<std::ptrdiff_t>(x->at + n));
            out.bytes = static_cast<uint32_t>(n);
            x->at += n;
            break;
        }
        case C::WriteData: {
            auto* x = context();
            if (!x) {
                out.hresult = static_cast<int32_t>(0x80070057);
                break;
            }
            x->data.insert(x->data.end(), in.data.begin(), in.data.end());
            out.bytes = static_cast<uint32_t>(in.data.size());
            break;
        }
        case C::EndTransfer: {
            const auto it = contexts_.find(in.context);
            if (it == contexts_.end()) {
                out.hresult = static_cast<int32_t>(0x80070057);
                break;
            }
            Context x = std::move(it->second);   // released whatever the camera makes of it
            contexts_.erase(it);
            if (x.write) x.response = cam_.handle(x.op, x.params, ptp::Data::Out, x.data, nullptr);
            out.responseCode = x.response.code;
            out.params = x.response.params;
            break;
        }
    }
    return out;
}

// ---------------------------------------------------------------- USB

void UsbPipe::answer(uint16_t type, uint16_t code, uint32_t tid, std::span<const uint8_t> payload) {
    ptp::Writer w;
    w.u32(static_cast<uint32_t>(12 + payload.size())).u16(type).u16(code).u32(tid).bytes(payload);
    out_.push_back(w.take());
}

void UsbPipe::write(std::span<const uint8_t> data) {
    ++writes;
    if (data.empty()) {
        ++emptyWrites;
        return;
    }
    ptp::Reader r(data);
    r.u32();
    const uint16_t type = r.u16();
    if (type == 1 && cam_.hasDataOut(ptp::Reader(data.subspan(6)).u16())) {
        pendingCommand_.assign(data.begin(), data.end());   // its data comes next
        return;
    }
    std::span<const uint8_t> payload;
    std::vector<uint8_t> command;
    if (type == 2) {
        command = std::move(pendingCommand_);
        payload = data.subspan(12);
    } else {
        command.assign(data.begin(), data.end());
    }
    ptp::Reader c(command);
    c.u32();
    c.u16();
    const uint16_t op = c.u16();
    const uint32_t tid = c.u32();
    std::vector<uint32_t> params;
    while (c.left() >= 4) params.push_back(c.u32());
    std::vector<uint8_t> in;
    const auto res = cam_.handle(op, params, type == 2 ? ptp::Data::Out : ptp::Data::In, payload, &in);
    if (res.code == 0) return;   // no answer at all
    if (badContainer) {
        badContainer = false;
        answer(7, 0, tid, {});
        return;
    }
    if (!in.empty()) answer(2, op, tid, in);
    if (events) {
        ptp::Writer e;
        e.u32(0xD215);   // (as a Sony reports a picture waiting: any event will do here)
        answer(4, 0xC203, 0, e.data());
    }
    if (staleResponse) {
        staleResponse = false;
        answer(3, ptp::kOk, tid + 1000, {});
    }
    ptp::Writer rp;
    for (auto p : res.params) rp.u32(p);
    answer(3, res.code, tid, rp.data());
}

std::size_t UsbPipe::readEvent(std::span<uint8_t> buf, std::chrono::milliseconds timeout) {
    const auto until = std::chrono::steady_clock::now() + timeout;
    for (;;) {
        if (auto e = cam_.takeEvent()) {
            const std::size_t n = std::min(buf.size(), e->size());
            std::copy_n(e->begin(), n, buf.begin());
            return n;
        }
        if (std::chrono::steady_clock::now() >= until) return 0;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
}

void UsbPipe::cancel(uint32_t) {
    ++cancels;
    if (requestsFail) throw ptp::LinkError("fake USB: request failed");
    if (!honorCancel) return;
    out_.clear();   // the rest of the data phase, and no response
    outAt_ = 0;
    zlpDue_ = false;
}

uint16_t UsbPipe::status() {
    if (requestsFail) throw ptp::LinkError("fake USB: request failed");
    if (busyStatus > 0) {
        --busyStatus;
        return ptp::kDeviceBusy;
    }
    return ptp::kOk;
}

void UsbPipe::reset() {
    ++resets;
    pendingCommand_.clear();
    cam_.resetPtp();
    if (requestsFail) throw ptp::LinkError("fake USB: request failed");
    if (ignoreReset) return;
    out_.clear();
    outAt_ = 0;
    zlpDue_ = false;
}

std::size_t UsbPipe::read(std::span<uint8_t> buf, std::chrono::milliseconds) {
    if (holdForEvents) {   // the camera won't answer while an event of its waits to be read
        for (int i = 0; i < 250 && cam_.eventsWaiting() > 0; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(2));
        if (cam_.eventsWaiting() > 0) throw ptp::LinkError("fake USB: no answer in time (an event waits)");
    }
    if (zlpDue_) {
        zlpDue_ = false;
        return 0;
    }
    if (out_.empty()) throw ptp::LinkError("fake USB: no answer in time");
    std::size_t n = 0;
    while (!out_.empty() && n < buf.size()) {
        const auto& c = out_.front();
        const std::size_t take = std::min(buf.size() - n, c.size() - outAt_);
        if (breakDownloads > 0 && c[4] == 2 && (c[6] | c[7] << 8) == ptp::kGetObject && outAt_ < breakAfter && outAt_ + take > breakAfter) {
            --breakDownloads;   // the bytes of this transfer lost; the rest of the container still to come
            outAt_ = breakAfter;
            throw ptp::LinkError("fake USB: the transfer failed");
        }
        std::copy_n(c.begin() + static_cast<std::ptrdiff_t>(outAt_), take, buf.begin() + static_cast<std::ptrdiff_t>(n));
        n += take;
        outAt_ += take;
        if (outAt_ < c.size()) break;   // the buffer is full
        const bool whole = c.size() % packet_ == 0;
        out_.pop_front();
        outAt_ = 0;
        if (!whole) break;              // a short packet ended the transfer
        if (zlp) {                      // an empty packet ends it: now, or as the next transfer
            if (n == buf.size()) zlpDue_ = true;
            break;
        }
        // no empty packet: the transfer runs on into the next container
    }
    return n;
}

}  // namespace fake
