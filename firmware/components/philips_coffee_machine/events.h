#pragma once

#include <string>

namespace esphome
{
    namespace philips_coffee_machine
    {
        // event log for the "Event Log" sensor (display on/off, buttons, restarts)
        void record_event(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
        bool pop_event(std::string &out);
        uint32_t events_dropped();
    } // namespace philips_coffee_machine
} // namespace esphome
