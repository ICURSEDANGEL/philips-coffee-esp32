#include "esphome/core/log.h"
#include "esphome/core/helpers.h"
#include <cstring>
#include <cstdarg>
#include <deque>
#include <esp_system.h>
#include "philips_coffee_machine.h"
#include "events.h"

#define MAINBOARD_BUFFER_SIZE size_t(19)
#define DISPLAY_BUFFER_SIZE size_t(12)

namespace esphome
{
    namespace philips_coffee_machine
    {

        static const char *TAG = "philips_coffee_machine";

        // event log
        static std::deque<std::string> g_events;
        static uint32_t g_event_seq = 0, g_events_dropped = 0;

        void record_event(const char *fmt, ...)
        {
            char msg[160];
            va_list args;
            va_start(args, fmt);
            vsnprintf(msg, sizeof(msg), fmt, args);
            va_end(args);
            // same event within 5 s: just count it
            static std::string last_msg;
            static uint32_t last_at = 0, repeats = 0;
            const uint32_t now_ms = millis();
            if (last_msg == msg && now_ms - last_at < 5000)
            {
                last_at = now_ms;
                repeats++;
                return;
            }
            if (repeats > 0)
            {
                char rep_line[220];
                snprintf(rep_line, sizeof(rep_line), "(previous line repeated %u more times)", (unsigned) repeats);
                repeats = 0;
                record_event("%s", rep_line);
            }
            last_msg = msg;
            last_at = now_ms;
            const uint32_t s = millis() / 1000;
            char line[200];
            snprintf(line, sizeof(line), "#%u up %uh%02um%02us: %s", (unsigned) ++g_event_seq,
                     (unsigned) (s / 3600), (unsigned) (s / 60 % 60), (unsigned) (s % 60), msg);
            ESP_LOGV("event", "%s", line);
            if (g_events.size() >= 40)
            {
                g_events.pop_front(); // drop the oldest
                g_events_dropped++;
            }
            g_events.emplace_back(line);
        }

        bool pop_event(std::string &out)
        {
            if (g_events.empty())
                return false;
            out = g_events.front();
            g_events.pop_front();
            return true;
        }

        uint32_t events_dropped() { return g_events_dropped; }

        static const char *reset_reason_text()
        {
            switch (esp_reset_reason())
            {
            case ESP_RST_POWERON: return "power on (machine was unplugged or switched at the mains)";
            case ESP_RST_SW: return "software restart (Restart button, update or HA-timeout)";
            case ESP_RST_PANIC: return "CRASH (panic)";
            case ESP_RST_INT_WDT: return "CRASH (interrupt watchdog)";
            case ESP_RST_TASK_WDT: return "CRASH (task watchdog)";
            case ESP_RST_WDT: return "CRASH (watchdog)";
            case ESP_RST_BROWNOUT: return "BROWNOUT (power dip)";
            case ESP_RST_EXT: return "reset pin";
            case ESP_RST_DEEPSLEEP: return "deep sleep";
            default: return "other";
            }
        }

        void PhilipsCoffeeMachine::setup()
        {
            power_pin_->setup();
            power_pin_->pin_mode(gpio::FLAG_OUTPUT);
            power_pin_->digital_write(initial_pin_state_);
            record_event("Board started - reset reason: %s (code %d)", reset_reason_text(), (int) esp_reset_reason());
        }

        void PhilipsCoffeeMachine::loop()
        {
            uint8_t display_buffer[DISPLAY_BUFFER_SIZE];
            uint8_t mainboard_buffer[MAINBOARD_BUFFER_SIZE];

            // Pipe display to mainboard
            if (display_uart_.available())
            {
                uint8_t size = std::min(size_t(display_uart_.available()), DISPLAY_BUFFER_SIZE);
                display_uart_.read_array(display_buffer, size);
                if (log_display_)
                    log_display_bytes_(display_buffer, size);
                scan_display_frames_(display_buffer, size);

                // Check if a action button is currently performing a long press
                bool long_pressing = false;
#ifdef USE_BUTTON
                for (philips_action_button::ActionButton *button : action_buttons_)
                {
                    if (button->is_long_pressing())
                    {
                        long_pressing = true;
                        break;
                    }
                }
#endif

                // Drop messages if button long-press is currently injecting messages
                if (!long_pressing)
                    forward_display_bytes_(display_buffer, size);
                if (millis() - last_message_from_display_time_ > POWER_STATE_TIMEOUT)
                {
                    ESP_LOGD(TAG, "Display started talking (after %u ms silence)", (unsigned) (millis() - last_message_from_display_time_));
                    if (display_silent_logged_ || last_message_from_display_time_ == 0)
                    {
                        record_event("Display ON (machine awake) after %u s silent", (unsigned) ((millis() - last_message_from_display_time_) / 1000));
                        first_frame_pending_ = true;
                    }
                }
                last_message_from_display_time_ = millis();
            }
            else if (pending_len_ > 0 && millis() - pending_since_ > 20)
            {
                // don't hold a partial message too long
                mainboard_uart_.write_array(pending_, pending_len_);
                pending_len_ = 0;
            }

            // settings mode tracking
            if (settings_open_request != 0)
            {
                enter_settings_mode_(settings_open_request);
                settings_open_request = 0;
            }
            if (settings_mode_ != 0)
            {
                const uint32_t now = millis();
                // settings mode is open once the Start light blinks
                if (settings_seen_since_ == 0 && panel_active() && raw_led_(16, false) != 0 &&
                    (int32_t)(last_message_from_mainboard_time_ - settings_mode_since_) > 0)
                    settings_seen_since_ = now;
                if (start_pressed_by_board)
                {
                    start_pressed_by_board = false;
                    store_setting_("saved by the board");
                    settings_mode_ = 0;
                }
                else if (!settings_sampled_ && settings_seen_since_ != 0 && now - settings_seen_since_ > 1500 && panel_active())
                {
                    store_setting_("shown when opened");
                    settings_sampled_ = true;
                }
                else if (now - settings_mode_since_ > 180000)
                    settings_mode_ = 0; // timeout
            }
            else
                start_pressed_by_board = false;

            // panel logging
            if (log_display_ && frame_len_ > 0 && millis() - frame_last_byte_ > 30)
                emit_display_frame_();

            // Read and forward until valid start bytes have been received
            while (mainboard_uart_.available())
            {
                mainboard_buffer[0] = mainboard_uart_.read();
                display_uart_.write(mainboard_buffer[0]);
                if (mainboard_buffer[0] == message_header[0])
                {
                    mainboard_buffer[1] = mainboard_uart_.read();
                    display_uart_.write(mainboard_buffer[1]);
                    if (mainboard_buffer[1] == message_header[1])
                    {
                        break;
                    }
                }
            }

            // Pipe to display
            if (mainboard_uart_.available())
            {
                uint8_t size = std::min(size_t(mainboard_uart_.available()), MAINBOARD_BUFFER_SIZE - 2);
                mainboard_uart_.read_array(mainboard_buffer + 2, size);

                display_uart_.write_array(mainboard_buffer + 2, size);

                if (size >= MAINBOARD_BUFFER_SIZE - 2)
                {
                    // Only process messages starting with start bytes
                    // Only process duplicate messages (crude checksum alternative)
                    // TODO: figure out how the checksum is calculated and only parse valid messages
                    if (mainboard_buffer[0] == message_header[0] &&
                        mainboard_buffer[1] == message_header[1] &&
                        std::equal(mainboard_buffer + 17, mainboard_buffer + 19, std::begin(last_mainboard_message_checksum_)))
                    {
                        if (mainboard_quiet_)
                        {
                            record_event("Mainboard started talking");
                            mainboard_quiet_ = false;
                        }
                        last_message_from_mainboard_time_ = millis();
                        update_panel_(mainboard_buffer);
#ifdef USE_TEXT_SENSOR
                        // Update status sensors
                        for (philips_status_sensor::StatusSensor *status_sensor : status_sensors_)
                            status_sensor->update_status(mainboard_buffer);

#ifdef USE_NUMBER
                        // Update beverage settings
                        for (philips_beverage_setting::BeverageSetting *beverage_setting : beverage_settings_)
                            beverage_setting->update_status(mainboard_buffer);
#endif
#endif
                    }
                    // retain last checksum for comparison with next checksum
                    std::copy_n(mainboard_buffer + 17, 2, last_mainboard_message_checksum_);
                }
            }

            if (!mainboard_quiet_ && last_message_from_mainboard_time_ != 0 && millis() - last_message_from_mainboard_time_ > 2000)
            {
                record_event("Mainboard went quiet");
                mainboard_quiet_ = true;
            }

            // Publish power state if required as long as the display is requesting messages
            if (millis() - last_message_from_display_time_ > POWER_STATE_TIMEOUT)
            {
                if (settings_mode_ != 0 && settings_seen_since_ != 0)
                    settings_mode_ = 0; // display off = left settings
                if (!display_silent_logged_)
                {
                    ESP_LOGD(TAG, "Display went silent");
                    if (last_message_from_display_time_ != 0)
                        record_event("Display OFF (machine asleep)");
                    power_msg_recorded_ = false;
                    display_silent_logged_ = true;
                }
#ifdef USE_SWITCH
                // Update power switches
                for (philips_power_switch::Power *power_switch : power_switches_)
                    power_switch->update_state(false);
#endif

#ifdef USE_TEXT_SENSOR
                // Update status sensors
                for (philips_status_sensor::StatusSensor *status_sensor : status_sensors_)
                    status_sensor->set_state_off();
#endif
            }
            else
            {
                display_silent_logged_ = false;
#ifdef USE_SWITCH
                // Update power switches
                for (philips_power_switch::Power *power_switch : power_switches_)
                    power_switch->update_state(true);
#endif
            }

            display_uart_.flush();
            mainboard_uart_.flush();
        }

        void PhilipsCoffeeMachine::scan_display_frames_(const uint8_t *data, size_t size)
        {
            for (size_t i = 0; i < size; i++)
            {
                const uint8_t b = data[i];
                if (sframe_len_ == 0 && b != message_header[0])
                    continue;
                if (sframe_len_ == 1 && b != message_header[1])
                {
                    sframe_len_ = (b == message_header[0]) ? 1 : 0;
                    continue;
                }
                sframe_[sframe_len_++] = b;
                if (sframe_len_ == sizeof(sframe_))
                {
                    on_display_frame_(sframe_);
                    sframe_len_ = 0;
                }
            }
        }

        void PhilipsCoffeeMachine::on_display_frame_(const uint8_t *f)
        {
            if (first_frame_pending_)
            {
                first_frame_pending_ = false;
                record_event("First display message: %s", format_hex_pretty(f, 12).c_str());
            }
            if (f[7] != 0 || f[8] != 0 || f[9] != 0)
            {
                // button pressed on the machine
                const uint32_t b = (uint32_t(f[7]) << 16) | (uint32_t(f[8]) << 8) | f[9];
                if (b != last_panel_button_)
                    record_event("Panel button pressed on the machine (code %02X.%02X.%02X, mode byte %02X)", f[7], f[8], f[9], f[2]);
                last_panel_button_ = b;
            }
            else
                last_panel_button_ = 0;
            const bool no_button = f[7] == 0 && f[8] == 0 && f[9] == 0;
            if (f[2] >= 4 && f[2] <= 9 && no_button)
            {
                if (settings_mode_ != f[2])
                    enter_settings_mode_(f[2]); // button held while off
                return;
            }
            if (settings_mode_ == 0)
                return;
            if (f[2] == 0 && f[7] == 0 && f[8] == 0 && f[9] == 0x01)
            {
                store_setting_("saved on the panel");
                settings_mode_ = 0;
            }
            else if (f[7] == 0x01)
                settings_mode_ = 0; // power = cancel
        }

        void PhilipsCoffeeMachine::enter_settings_mode_(uint8_t mode)
        {
            settings_mode_ = mode;
            settings_mode_since_ = millis();
            settings_seen_since_ = 0;
            settings_sampled_ = false;
            ESP_LOGD(TAG, "Settings mode %u opened", (unsigned) mode);
        }

        int8_t PhilipsCoffeeMachine::count_setting_lights_(uint8_t mode) const
        {
            if (!panel_active())
                return -1;
            switch (mode)
            {
            case 4: // temperature: cup-size lights
                return (raw_led_(11, false) != 0) + (raw_led_(10, true) != 0) + (raw_led_(10, false) != 0);
            case 5: // water hardness: strength lights + ground coffee light
            case 9: // stand-by time: same lights
                return (raw_led_(9, false) != 0) + (raw_led_(8, true) != 0) + (raw_led_(8, false) != 0) + (raw_led_(9, true) != 0);
            case 7: // beeps: coffee light
                return raw_led_(5, false) != 0;
            case 8: // AquaClean reminders: AquaClean light
                return raw_led_(11, true) != 0;
            default:
                return -1;
            }
        }

        void PhilipsCoffeeMachine::store_setting_(const char *why)
        {
            const int8_t v = count_setting_lights_(settings_mode_);
            if (v < 0)
                return;
            if ((settings_mode_ == 4 && v < 1) || ((settings_mode_ == 5 || settings_mode_ == 9) && v < 1))
                return; // lights not showing yet
            ESP_LOGI(TAG, "Machine setting %u = %d (%s)", (unsigned) settings_mode_, (int) v, why);
            if (settings_[settings_mode_] != v)
            {
                settings_[settings_mode_] = v;
                settings_version_++;
            }
        }

        void PhilipsCoffeeMachine::log_display_bytes_(const uint8_t *data, size_t size)
        {
            for (size_t i = 0; i < size; i++)
            {
                // a new D5 55 header ends the previous message
                if (frame_len_ >= 2 && frame_[frame_len_ - 1] == message_header[0] && data[i] == message_header[1])
                {
                    frame_len_--;
                    emit_display_frame_();
                    frame_[frame_len_++] = message_header[0];
                }
                if (frame_len_ >= sizeof(frame_))
                    emit_display_frame_();
                frame_[frame_len_++] = data[i];
            }
            frame_last_byte_ = millis();
        }

        void PhilipsCoffeeMachine::emit_display_frame_()
        {
            if (frame_len_ == 0)
                return;
            const uint32_t now = millis();
            const bool same = frame_len_ == last_logged_len_ && std::equal(frame_, frame_ + frame_len_, last_logged_);
            if (!same || now - last_logged_time_ > 2000)
            {
                ESP_LOGI(TAG, "display: %s%s", format_hex_pretty(frame_, frame_len_).c_str(), same ? " (repeat)" : "");
                std::copy_n(frame_, frame_len_, last_logged_);
                last_logged_len_ = frame_len_;
                last_logged_time_ = now;
            }
            frame_len_ = 0;
        }

        static bool is_prefix_of(const uint8_t *data, uint8_t len, const std::vector<uint8_t> &message)
        {
            return len <= message.size() && std::equal(data, data + len, message.begin());
        }

        void PhilipsCoffeeMachine::forward_display_bytes_(const uint8_t *data, size_t size)
        {
            for (size_t i = 0; i < size; i++)
            {
                if (pending_len_ == 0)
                    pending_since_ = millis();
                pending_[pending_len_++] = data[i];

                while (pending_len_ > 0)
                {
                    const bool with_clean = is_prefix_of(pending_, pending_len_, command_power_with_cleaning);
                    const bool without_clean = is_prefix_of(pending_, pending_len_, command_power_without_cleaning);
                    if (with_clean || without_clean)
                    {
                        if (pending_len_ == command_power_with_cleaning.size())
                        {
                            // power on from the machine's own button
                            bool clean = with_clean;
                            if (rinse_override_ >= 0)
                                clean = rinse_override_ == 1;
                            if (clean != with_clean)
                                ESP_LOGI(TAG, "Power button: rinse %s (set by 'Rinse at Power On')", clean ? "ON" : "OFF");
                            if (!power_msg_recorded_)
                            {
                                power_msg_recorded_ = true;
                                record_event("Power-on message from the machine's own display (rinse %s)", clean ? "on" : "off");
                            }
                            mainboard_uart_.write_array(clean ? command_power_with_cleaning : command_power_without_cleaning);
                            pending_len_ = 0;
                        }
                        break; // wait for more bytes
                    }
                    // not power on, pass it through
                    mainboard_uart_.write_byte(pending_[0]);
                    std::memmove(pending_, pending_ + 1, --pending_len_);
                }
            }
        }

        void PhilipsCoffeeMachine::send_rinse()
        {
            ESP_LOGI(TAG, "Rinse requested");
            record_event("Board sent rinse");
            for (unsigned int i = 0; i <= power_message_repetitions_; i++)
                mainboard_uart_.write_array(command_power_with_cleaning);
            mainboard_uart_.flush();
        }

        void PhilipsCoffeeMachine::update_panel_(const uint8_t *msg)
        {
            bool changed = false;
            const uint32_t now = millis();
            for (uint8_t i = 2; i < 17; i++)
            {
                if (msg[i] == panel_[i])
                    continue;
                changed = true;
                for (uint8_t f = 0; f < 2; f++)
                {
                    const uint8_t shift = f * 3;
                    if (((panel_[i] >> shift) & 0x07) != ((msg[i] >> shift) & 0x07))
                    {
                        led_toggle_[i][f][1] = led_toggle_[i][f][0];
                        led_toggle_[i][f][0] = now;
                    }
                }
                panel_[i] = msg[i];
            }
            if (changed)
                ESP_LOGD(TAG, "panel: %s", format_hex_pretty(msg + 2, 15).c_str());
        }

        void PhilipsCoffeeMachine::dump_config()
        {
            ESP_LOGCONFIG(TAG, "Philips Coffee Machine");
            display_uart_.check_uart_settings(115200, 1, uart::UART_CONFIG_PARITY_NONE, 8);
            mainboard_uart_.check_uart_settings(115200, 1, uart::UART_CONFIG_PARITY_NONE, 8);
        }

    } // namespace philips_coffee_machine
} // namespace esphome