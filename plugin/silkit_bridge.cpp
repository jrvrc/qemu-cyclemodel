/*
 * Copyright (c) 2026 jrvrc
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * SIL Kit bridge for the QEMU cyclemodel plugin. The plugin is C; this file is
 * C++ because the SIL Kit API is C++. All state is hidden behind the opaque
 * SilKitBridge handle declared in silkit_bridge.h.
 */
#include "silkit_bridge.h"

#include "silkit/SilKit.hpp"
#include "silkit/services/orchestration/all.hpp"
#include "silkit/services/pubsub/all.hpp"
#include "silkit/util/Span.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <exception>
#include <future>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <thread>

#include <inttypes.h>

struct SilKitBridge {
    std::unique_ptr<SilKit::IParticipant> participant;
    SilKit::Services::Orchestration::ILifecycleService *lifecycle = nullptr;
    SilKit::Services::PubSub::IDataPublisher *publisher = nullptr;
    SilKit::Services::PubSub::IDataSubscriber *subscriber = nullptr;
    FILE *log = nullptr;

    std::future<SilKit::Services::Orchestration::ParticipantState> lifecycle_future;
    bool started = false;

    std::atomic<bool> ready{false};
    std::mutex mu;
    std::condition_variable cv;
    uint64_t last_seq = 0;
    bool got_end = false;
};

extern "C" SilKitBridge *silkit_bridge_create(const char *name, const char *uri,
                                              const char *prefix, const char *log_path)
{
    auto *b = new (std::nothrow) SilKitBridge();
    if (!b) {
        return nullptr;
    }
    try {
        if (log_path) {
            b->log = fopen(log_path, "w");
            if (!b->log) {
                fprintf(stderr, "cyclemodel: cannot open SIL Kit log %s\n", log_path);
            }
        }

        auto config = SilKit::Config::ParticipantConfigurationFromString("");
        b->participant = SilKit::CreateParticipant(config, name, uri);

        b->lifecycle = b->participant->CreateLifecycleService(
            {SilKit::Services::Orchestration::OperationMode::Autonomous});

        const std::string tx_topic = std::string(prefix) + "/" + SILKIT_TOPIC_TX;
        const std::string rx_topic = std::string(prefix) + "/" + SILKIT_TOPIC_RX;

        b->publisher = b->participant->CreateDataPublisher(
            "tx", SilKit::Services::PubSub::PubSubSpec(tx_topic, SILKIT_MEDIA_TYPE), 4096);

        b->subscriber = b->participant->CreateDataSubscriber(
            "rx", SilKit::Services::PubSub::PubSubSpec(rx_topic, SILKIT_MEDIA_TYPE),
            [b](SilKit::Services::PubSub::IDataSubscriber *,
                const SilKit::Services::PubSub::DataMessageEvent &event) {
                if (event.data.size() < sizeof(SilKitRx)) {
                    return;
                }
                SilKitRx rx;
                std::memcpy(&rx, event.data.data(), sizeof(rx));
                std::lock_guard<std::mutex> lock(b->mu);
                b->last_seq = rx.seq;
                if (rx.status == SILKIT_RX_END) {
                    b->got_end = true;
                }
                b->cv.notify_all();
            });

        b->lifecycle->SetCommunicationReadyHandler([b]() { b->ready = true; });
        b->lifecycle_future = b->lifecycle->StartLifecycle();
        b->started = true;

        const auto deadline =
            std::chrono::steady_clock::now() + std::chrono::milliseconds(5000);
        while (!b->ready && std::chrono::steady_clock::now() < deadline) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        if (!b->ready) {
            fprintf(stderr, "cyclemodel: SIL Kit participant '%s' did not become ready\n", name);
        }
    } catch (const std::exception &e) {
        fprintf(stderr, "cyclemodel: SIL Kit: %s\n", e.what());
        b->participant.reset();
        if (b->log) {
            fclose(b->log);
        }
        delete b;
        return nullptr;
    }
    return b;
}

extern "C" int silkit_bridge_publish(SilKitBridge *b, const SilKitTx *tx)
{
    if (!b || !b->publisher) {
        return -1;
    }
    try {
        const SilKit::Util::Span<const uint8_t> span(
            reinterpret_cast<const uint8_t *>(tx), sizeof(*tx));
        b->publisher->Publish(span);
    } catch (const std::exception &e) {
        fprintf(stderr, "cyclemodel: SIL Kit publish: %s\n", e.what());
        return -1;
    }
    if (b->log) {
        fprintf(b->log,
                "{\"seq\":%" PRIu64 ",\"cycle\":%" PRIu64 ",\"ns\":%" PRIu64
                ",\"addr\":%" PRIu64 ",\"size\":%u,\"flags\":%u,\"write\":%s"
                ",\"data\":%" PRIu64 ",\"cost_cycles\":%" PRIu64
                ",\"hz\":%" PRIu64 "}\n",
                tx->seq, tx->cycle, tx->ns, tx->addr, tx->size, tx->flags,
                (tx->flags & SILKIT_TX_WRITE) ? "true" : "false", tx->data,
                tx->cost_cycles, tx->hz);
        fflush(b->log);
    }
    return 0;
}

extern "C" int silkit_bridge_wait(SilKitBridge *b, uint64_t seq, int timeout_ms)
{
    if (!b) {
        return -1;
    }
    std::unique_lock<std::mutex> lock(b->mu);
    const bool ok = b->cv.wait_for(lock, std::chrono::milliseconds(timeout_ms), [&]() {
        return b->got_end && b->last_seq >= seq;
    });
    return ok ? 0 : -1;
}

extern "C" void silkit_bridge_destroy(SilKitBridge *b)
{
    if (!b) {
        return;
    }
    try {
        if (b->lifecycle && b->started) {
            b->lifecycle->Stop("cyclemodel done");
            if (b->lifecycle_future.valid()) {
                b->lifecycle_future.get();
            }
        }
        b->participant.reset();
    } catch (const std::exception &e) {
        fprintf(stderr, "cyclemodel: SIL Kit shutdown: %s\n", e.what());
    }
    if (b->log) {
        fclose(b->log);
    }
    delete b;
}