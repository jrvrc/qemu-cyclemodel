/*
 * Copyright (c) 2026 jrvrc
 * SPDX-License-Identifier: Apache-2.0
 */
#include "silkit_sc_bridge.hpp"

#include "silkit/SilKit.hpp"
#include "silkit/services/orchestration/all.hpp"
#include "silkit/services/pubsub/all.hpp"
#include "silkit/util/Span.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <deque>
#include <exception>
#include <future>
#include <mutex>
#include <string>
#include <thread>

#include <inttypes.h>

namespace cyclemodel {
namespace {

/*
 * Bridge between the SIL Kit communication thread and the SystemC kernel.
 * push() may be called from the communication thread; async_request_update()
 * schedules update(), which notifies the event in the SystemC thread.
 */
class TxQueue : public sc_core::sc_prim_channel {
public:
    explicit TxQueue(const char *name) : sc_core::sc_prim_channel(name) {}

    void push(const SilKitTx &tx, bool notify)
    {
        {
            std::lock_guard<std::mutex> lock(mu_);
            queue_.push_back(tx);
        }
        if (notify) {
            async_request_update();
        }
    }

    bool pop(SilKitTx &tx)
    {
        std::lock_guard<std::mutex> lock(mu_);
        if (queue_.empty()) {
            return false;
        }
        tx = queue_.front();
        queue_.pop_front();
        return true;
    }

    sc_core::sc_event &event() { return event_; }

    void update() override { event_.notify(sc_core::SC_ZERO_TIME); }

private:
    std::mutex mu_;
    std::deque<SilKitTx> queue_;
    sc_core::sc_event event_;
};

} // namespace

struct SilKitScBridge::Impl {
    BridgeConfig cfg;
    TxQueue queue;
    std::unique_ptr<SilKit::IParticipant> participant;
    SilKit::Services::Orchestration::ILifecycleService *lifecycle = nullptr;
    SilKit::Services::PubSub::IDataPublisher *publisher = nullptr;
    SilKit::Services::PubSub::IDataSubscriber *subscriber = nullptr;
    FILE *log = nullptr;
    std::atomic<bool> closing{false};
    std::atomic<bool> running{false};
    std::future<SilKit::Services::Orchestration::ParticipantState> lifecycle_future;
    bool started = false;

    Impl(const BridgeConfig &config, const std::string &module_name)
        : cfg(config), queue((module_name + "_txq").c_str())
    {
        if (!cfg.log_path.empty()) {
            log = fopen(cfg.log_path.c_str(), "w");
            if (!log) {
                std::fprintf(stderr, "silkit_sc: cannot open log %s\n", cfg.log_path.c_str());
            }
        }

        auto participant_config = SilKit::Config::ParticipantConfigurationFromString("");
        participant = SilKit::CreateParticipant(participant_config, cfg.participant,
                                                cfg.registry_uri);
        lifecycle = participant->CreateLifecycleService(
            {SilKit::Services::Orchestration::OperationMode::Autonomous});

        const std::string tx_topic = cfg.topic_prefix + "/" + SILKIT_TOPIC_TX;
        const std::string rx_topic = cfg.topic_prefix + "/" + SILKIT_TOPIC_RX;

        publisher = participant->CreateDataPublisher(
            "rx", SilKit::Services::PubSub::PubSubSpec(rx_topic, SILKIT_MEDIA_TYPE), 4096);

        subscriber = participant->CreateDataSubscriber(
            "tx", SilKit::Services::PubSub::PubSubSpec(tx_topic, SILKIT_MEDIA_TYPE),
            [this](SilKit::Services::PubSub::IDataSubscriber *,
                   const SilKit::Services::PubSub::DataMessageEvent &event) {
                if (closing.load()) {
                    return;
                }
                if (event.data.size() < sizeof(SilKitTx)) {
                    return;
                }
                SilKitTx tx;
                std::memcpy(&tx, event.data.data(), sizeof(tx));
                if (tx.version != SILKIT_WIRE_VERSION) {
                    return;
                }
                queue.push(tx, running.load());
            });
    }

    ~Impl() { stop(); }

    void start()
    {
        if (lifecycle) {
            lifecycle_future = lifecycle->StartLifecycle();
            started = true;
        }
    }

    void stop()
    {
        if (closing.exchange(true)) {
            return;
        }
        try {
            if (lifecycle && started) {
                lifecycle->Stop("systemc bridge done");
                if (lifecycle_future.valid()) {
                    lifecycle_future.get();
                }
            }
            participant.reset();
        } catch (const std::exception &e) {
            std::fprintf(stderr, "silkit_sc: shutdown: %s\n", e.what());
        }
        if (log) {
            fclose(log);
            log = nullptr;
        }
    }

    void publish_response(const SilKitTx &tx, uint64_t data, uint64_t sc_ns,
                          uint64_t delay_ns, bool ok)
    {
        if (!publisher) {
            return;
        }
        SilKitRx rx{};
        rx.seq = tx.seq;
        rx.qemu_cycle = tx.cycle;
        rx.qemu_ns = tx.ns;
        rx.sc_ns = sc_ns;
        rx.delay_ns = delay_ns;
        rx.data = data;
        rx.version = SILKIT_WIRE_VERSION;
        rx.status = ok ? SILKIT_RX_OK : SILKIT_RX_ERROR;
        const SilKit::Util::Span<const uint8_t> span(
            reinterpret_cast<const uint8_t *>(&rx), sizeof(rx));
        try {
            publisher->Publish(span);
        } catch (const std::exception &e) {
            std::fprintf(stderr, "silkit_sc: publish response: %s\n", e.what());
        }
    }

    void publish_end(const SilKitTx &tx)
    {
        if (!publisher) {
            return;
        }
        SilKitRx rx{};
        rx.seq = tx.seq;
        rx.qemu_cycle = tx.cycle;
        rx.qemu_ns = tx.ns;
        rx.version = SILKIT_WIRE_VERSION;
        rx.status = SILKIT_RX_END;
        const SilKit::Util::Span<const uint8_t> span(
            reinterpret_cast<const uint8_t *>(&rx), sizeof(rx));
        try {
            publisher->Publish(span);
        } catch (const std::exception &e) {
            std::fprintf(stderr, "silkit_sc: publish end: %s\n", e.what());
        }
    }

    void log_record(const SilKitTx &tx, uint64_t data, uint64_t sc_ns,
                    uint64_t delay_ns, bool ok)
    {
        if (!log) {
            return;
        }
        std::fprintf(log,
                     "{\"seq\":%" PRIu64 ",\"qemu_cycle\":%" PRIu64
                     ",\"qemu_ns\":%" PRIu64 ",\"addr\":%" PRIu64 ",\"size\":%u"
                     ",\"write\":%s,\"data\":%" PRIu64 ",\"cost_cycles\":%" PRIu64
                     ",\"hz\":%" PRIu64 ",\"sc_ns\":%" PRIu64
                     ",\"delay_ns\":%" PRIu64 ",\"ok\":%s}\n",
                     tx.seq, tx.cycle, tx.ns, tx.addr, tx.size,
                     (tx.flags & SILKIT_TX_WRITE) ? "true" : "false", data,
                     tx.cost_cycles, tx.hz, sc_ns, delay_ns, ok ? "true" : "false");
        std::fflush(log);
    }
};

SilKitScBridge::SilKitScBridge(sc_core::sc_module_name name, const BridgeConfig &config)
    : sc_core::sc_module(name), socket("socket"),
      impl_(std::make_unique<Impl>(config, std::string(name)))
{
    SC_THREAD(run);
    SC_THREAD(keepalive);
}

SilKitScBridge::~SilKitScBridge() = default;

/*
 * The kernel starves if the only process waits on an event with no timed
 * activity. The keepalive advances idle time in 10 ms steps so that sc_start()
 * keeps running until the QEMU END record stops the simulation. Per-access
 * delay_ns is unaffected by this idle time.
 */
void SilKitScBridge::keepalive()
{
    for (;;) {
        sc_core::wait(10, sc_core::SC_MS);
    }
}

void SilKitScBridge::run()
{
    impl_->running = true;
    impl_->start();

    for (;;) {
        SilKitTx tx;
        if (!impl_->queue.pop(tx)) {
            sc_core::wait(impl_->queue.event());
            continue;
        }
        if (tx.flags & SILKIT_TX_END) {
            impl_->publish_end(tx);
            /* give the SIL Kit communication thread time to transmit END */
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            break;
        }
        handle(tx);
    }
    sc_core::sc_stop();
}

void SilKitScBridge::handle(const SilKitTx &tx)
{
    const unsigned size = tx.size ? tx.size : 4;
    if (size > 16) {
        impl_->publish_response(tx, 0, 0, 0, false);
        return;
    }

    alignas(8) uint8_t buffer[16] = {0};
    if (tx.flags & SILKIT_TX_WRITE) {
        std::memcpy(buffer, &tx.data, std::min<unsigned>(size, sizeof(tx.data)));
    }

    tlm::tlm_generic_payload payload;
    payload.set_command((tx.flags & SILKIT_TX_WRITE) ? tlm::TLM_WRITE_COMMAND
                                                     : tlm::TLM_READ_COMMAND);
    payload.set_address(tx.addr);
    payload.set_data_ptr(buffer);
    payload.set_data_length(size);
    payload.set_streaming_width(size);
    payload.set_byte_enable_ptr(nullptr);
    payload.set_dmi_allowed(false);
    payload.set_response_status(tlm::TLM_INCOMPLETE_RESPONSE);

    sc_core::sc_time delay = sc_core::SC_ZERO_TIME;
    socket->b_transport(payload, delay);
    sc_core::wait(delay);

    uint64_t data = 0;
    if (!(tx.flags & SILKIT_TX_WRITE)) {
        std::memcpy(&data, buffer, std::min<unsigned>(size, sizeof(data)));
    }

    const uint64_t sc_ns =
        static_cast<uint64_t>(sc_core::sc_time_stamp().to_seconds() * 1e9);
    const uint64_t delay_ns = static_cast<uint64_t>(delay.to_seconds() * 1e9);
    const bool ok = payload.get_response_status() == tlm::TLM_OK_RESPONSE;

    impl_->log_record(tx, data, sc_ns, delay_ns, ok);
    impl_->publish_response(tx, data, sc_ns, delay_ns, ok);
}

} // namespace cyclemodel