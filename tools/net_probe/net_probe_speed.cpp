// net_probe's --speedtest: rising rates, down then up, one second each, and
// the report. The other parts are beside it (net_probe.h).

#include "net_probe.h"

#include <cstdio>

// --speedtest: rising rates, down then up, one second each.
static const uint32_t SPEED_RATES_KBPS[] = {5000, 10000, 20000, 50000, 100000, 200000};
constexpr uint32_t SPEED_RATE_COUNT = sizeof(SPEED_RATES_KBPS) / sizeof(SPEED_RATES_KBPS[0]);
constexpr uint32_t SPEED_TEST_MS = 1000;
constexpr double   SPEED_MAX_LOSS = 0.02;

void net_probe_speed_next(NetClient* client, SpeedProbe* speed)
{
    if (speed->step >= SPEED_RATE_COUNT)
    {
        if (speed->direction == NetSpeedDirection::up)
        {
            speed->done = true;
            return;
        }
        speed->direction = NetSpeedDirection::up;
        speed->step = 0;
    }
    uint32_t id = speed->next_id++;
    uint32_t rate = SPEED_RATES_KBPS[speed->step];
    uint8_t out[32];
    size_t size = net_speed_write_request(out, sizeof(out), id, speed->direction, rate, SPEED_TEST_MS);
    net_client_send(client, NetChannel::control, out, size);
    double now = net_seconds();
    if (speed->direction == NetSpeedDirection::down)
    {
        net_speed_receiver_start(&speed->receiver, id, 0, 0.0);
    }
    else
    {
        net_speed_sender_start(&speed->sender, id, 0, rate, SPEED_TEST_MS, now);
    }
    speed->waiting = true;
}

// A report: one line of the table, then the next rate (or the next
// direction once the loss is too high).
void net_probe_speed_report(NetClient* client, SpeedProbe* speed, const NetSpeedReport* report)
{
    if (!speed->waiting || report->direction != speed->direction)
    {
        return;
    }
    double sent = 0.0;
    double received = 0.0;
    double bytes = 0.0;
    double seconds = 0.0;
    if (report->direction == NetSpeedDirection::down)
    {
        if (report->id != speed->receiver.id)
        {
            return;
        }
        NetSpeedReport ours;
        net_speed_receiver_report(&speed->receiver, NetSpeedDirection::down, &ours);
        sent = report->packets;
        received = ours.packets;
        bytes = static_cast<double>(ours.bytes);
        seconds = report->seconds;
        speed->receiver.active = false;
    }
    else
    {
        if (report->id != speed->sender.id)
        {
            return;
        }
        sent = speed->sender.sent;
        received = report->packets;
        bytes = static_cast<double>(report->bytes);
        seconds = speed->sender.duration;
    }
    double loss = sent > 0.0 ? 1.0 - received / sent : 1.0;
    loss = loss < 0.0 ? 0.0 : loss;
    double mbps = seconds > 0.0 ? bytes * 8.0 / seconds / 1000000.0 : 0.0;
    std::printf("speed %s  asked %6.1f Mbit/s  got %6.1f Mbit/s  loss %5.1f%%  (%u of %u packets)\n",
                report->direction == NetSpeedDirection::down ? "down" : "up  ",
                SPEED_RATES_KBPS[speed->step] / 1000.0, mbps, loss * 100.0, static_cast<unsigned>(received),
                static_cast<unsigned>(sent));
    // The host shows it too (SETTINGS > NETWORK).
    NetSpeedResult result;
    result.direction = report->direction;
    result.asked_kbps = SPEED_RATES_KBPS[speed->step];
    result.got_kbps = static_cast<uint32_t>(mbps * 1000.0);
    result.loss_per_mille = static_cast<uint16_t>(loss * 1000.0 + 0.5);
    uint8_t out[32];
    net_client_send(client, NetChannel::control, out, net_speed_write_result(out, sizeof(out), &result));
    speed->waiting = false;
    speed->step = loss > SPEED_MAX_LOSS ? SPEED_RATE_COUNT : speed->step + 1;
    net_probe_speed_next(client, speed);
}
