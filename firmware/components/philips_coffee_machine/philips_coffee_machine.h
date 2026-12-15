#pragma once

#include "esphome/core/component.h"
#include "esphome/components/uart/uart.h"
#include "commands.h"
#include "events.h"
#ifdef USE_SWITCH
#include "switch/power.h"
#endif
#ifdef USE_BUTTON
#include "button/action_button.h"
#endif
#ifdef USE_TEXT_SENSOR
#include "text_sensor/status_sensor.h"
#ifdef USE_NUMBER
#include "number/beverage_setting.h"
#endif
#endif

#define POWER_STATE_TIMEOUT 500

namespace esphome
{
    namespace philips_coffee_machine
    {

        class PhilipsCoffeeMachine : public Component
        {
        public:
            void setup() override;
            void loop() override;
            void dump_config() override;

            /**
             * @brief Set the reference to the uart port connected to the display
             *
             * @param uart display uart reference
             */
            void register_display_uart(uart::UARTComponent *uart)
            {
                display_uart_ = uart::UARTDevice(uart);
            };

            /**
             * @brief Set the reference to the uart port connected to the Mainboard
             *
             * @param uart Mainboard uart reference
             */
            void register_mainboard_uart(uart::UARTComponent *uart)
            {
                mainboard_uart_ = uart::UARTDevice(uart);
            };

            /**
             * @brief Sets the pin used for power tripping the display unit
             *
             * @param pin GPIO pin
             */
            void set_power_pin(GPIOPin *pin)
            {
                power_pin_ = pin;
            };

            /**
             * @brief Sets the invert status of the power pin
             */
            void set_invert_power_pin(bool invert)
            {
                initial_pin_state_ = !invert;
            }

            /**
             * @brief Timer period for which the power pin is inverted
             *
             * @param time power trip length in ms
             */
            void set_power_trip_delay(uint32_t time)
            {
                power_trip_delay_ = time;
            }

            /**
             * @brief The number of message repetitions used while turning on the machine
             *
             * @param count numer of message to use
             */
            void set_power_message_repetitions(uint count)
            {
                power_message_repetitions_ = count;
            }

#ifdef USE_SWITCH
            /**
             * @brief Reference to a power switch object.
             * The switch state will be updated based on the presence/absence of display update messages.
             *
             * @param power_switch a power_switch reference
             */
            void register_power_switch(philips_power_switch::Power *power_switch)
            {
                power_switch->set_mainboard_uart(&mainboard_uart_);
                power_switch->set_power_pin(power_pin_);
                power_switch->set_power_trip_delay(power_trip_delay_);
                power_switch->set_power_message_repetitions(power_message_repetitions_);
                power_switch->set_initial_state(&initial_pin_state_);
                power_switches_.push_back(power_switch);
            };
#endif

#ifdef USE_BUTTON
            /**
             * @brief Adds an action button to this controller.
             * No reference is stored, but the correct uart references is passed along.
             *
             * @param action_button Action button which will be added to this controller
             */
            void add_action_button(philips_action_button::ActionButton *action_button)
            {
                action_button->set_uart_device(&mainboard_uart_);
                action_buttons_.push_back(action_button);
            }
#endif

#ifdef USE_TEXT_SENSOR
            /**
             * @brief Adds a status sensor to this controller
             * @param status_sensor reference to a status sensor
             */
            void add_status_sensor(philips_status_sensor::StatusSensor *status_sensor)
            {
                status_sensors_.push_back(status_sensor);
            }

#ifdef USE_NUMBER
            /**
             * @brief Adds a beverage setting entity to this controller
             * @param beverage_setting reference to a beverage setting entity
             */
            void add_beverage_setting(philips_beverage_setting::BeverageSetting *beverage_setting)
            {
                beverage_setting->set_uart_device(&mainboard_uart_);
                beverage_settings_.push_back(beverage_setting);
            }

#endif
#endif

            /**
             * @brief LED state. Each byte has two LEDs (bits 0-2 and 3-5)
             *
             * @return 0 = off, 1 = dim, 2 = on, 3 = blinking
             */
            uint8_t led_state(uint8_t byte_index, bool high) const
            {
                if (byte_index < 2 || byte_index > 16 || !panel_active())
                    return 0;
                const uint8_t f = high ? 1 : 0;
                // changed twice recently = blinking
                if (led_toggle_[byte_index][f][1] != 0 && millis() - led_toggle_[byte_index][f][1] < LED_BLINK_WINDOW)
                    return 3;
                const uint8_t v = (panel_[byte_index] >> (f * 3)) & 0x07;
                if (v == 0)
                    return 0;
                return v >= 5 ? 2 : 1;
            }

            /**
             * @brief Rinse or not when the machine's own power button is used
             */
            void set_rinse_on_power(bool rinse) { rinse_override_ = rinse ? 1 : 0; }

            /// @brief Rinse now
            void send_rinse();

            /// @brief true while the mainboard is sending panel messages (machine on)
            bool panel_active() const { return last_message_from_mainboard_time_ != 0 && millis() - last_message_from_mainboard_time_ < 2000; }

            /**
             * @brief Last known machine setting (-1 = unknown).
             * 4 temperature, 5 water hardness, 7 beeps, 8 AquaClean reminders, 9 standby
             */
            int8_t setting_value(uint8_t mode) const { return mode < 10 ? settings_[mode] : -1; }
            uint32_t settings_version() const { return settings_version_; }

            /// @brief log what the panel sends
            void set_log_display(bool on) { log_display_ = on; frame_len_ = 0; last_logged_len_ = 0; }

        private:
            /// @brief machine-settings tracker
            void scan_display_frames_(const uint8_t *data, size_t size);
            void on_display_frame_(const uint8_t *frame);
            void enter_settings_mode_(uint8_t mode);
            void store_setting_(const char *why);
            int8_t count_setting_lights_(uint8_t mode) const;
            uint8_t raw_led_(uint8_t byte_index, bool high) const { return (panel_[byte_index] >> (high ? 3 : 0)) & 0x07; }
            uint8_t sframe_[12] = {0};
            uint8_t sframe_len_ = 0;
            uint8_t settings_mode_ = 0;
            uint32_t settings_mode_since_ = 0;
            uint32_t settings_seen_since_ = 0;
            bool settings_sampled_ = false;
            int8_t settings_[10] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
            uint32_t settings_version_ = 0;

            /// @brief panel-input logging (off by default)
            void log_display_bytes_(const uint8_t *data, size_t size);
            void emit_display_frame_();
            bool log_display_ = false;
            uint8_t frame_[32] = {0};
            uint8_t frame_len_ = 0;
            uint32_t frame_last_byte_ = 0;
            uint8_t last_logged_[32] = {0};
            uint8_t last_logged_len_ = 0;
            uint32_t last_logged_time_ = 0;

            /// @brief forward display -> mainboard (changes rinse on power on if needed)
            void forward_display_bytes_(const uint8_t *data, size_t size);
            /// @brief bytes waiting in case it's a power on message
            uint8_t pending_[16] = {0};
            uint8_t pending_len_ = 0;
            uint32_t pending_since_ = 0;
            /// @brief -1 = pass through unchanged, 0 = force no rinse, 1 = force rinse
            int8_t rinse_override_ = -1;
            bool display_silent_logged_ = false;
            /// @brief event recorder state
            bool first_frame_pending_ = false;
            bool power_msg_recorded_ = false;
            bool mainboard_quiet_ = true;
            uint32_t last_panel_button_ = 0;

            /// @brief record a valid mainboard->display message for LED tracking
            void update_panel_(const uint8_t *msg);

            static const uint32_t LED_BLINK_WINDOW = 1600;
            /// @brief last valid mainboard->display message
            uint8_t panel_[19] = {0};
            /// @brief per byte, per LED field: time of the last two changes
            uint32_t led_toggle_[17][2][2] = {};

            uint32_t last_message_from_mainboard_time_ = 0;
            uint32_t last_message_from_display_time_ = 0;

            /// @brief last mainboard checksum (messages must match twice)
            uint8_t last_mainboard_message_checksum_[2] = {0x00};

            /// @brief reference to uart connected to the display unit
            uart::UARTDevice display_uart_;

            /// @brief reference to uart connected to the mainboard
            uart::UARTDevice mainboard_uart_;

            /// @brief pin connect to display panel power transistor/mosfet
            GPIOPin *power_pin_;

            /// @brief the initial power pin state (may be inverted through user configuration)
            bool initial_pin_state_ = true;

            /// @brief the number of message repetitions to use while turning on the machine
            uint power_message_repetitions_ = 5;

            /// @brief length of power outage applied to the display
            uint32_t power_trip_delay_ = 500;

#ifdef USE_SWITCH
            /// @brief power switch reference
            std::vector<philips_power_switch::Power *> power_switches_;
#endif

#ifdef USE_TEXT_SENSOR
            /// @brief list of status sensors to update with messages
            std::vector<philips_status_sensor::StatusSensor *> status_sensors_;

#ifdef USE_NUMBER
            /// @brief list of registered beverage settings
            std::vector<philips_beverage_setting::BeverageSetting *> beverage_settings_;
#endif
#endif

#ifdef USE_BUTTON
            /// @brief list of registered action buttons
            std::vector<philips_action_button::ActionButton *> action_buttons_;
#endif
        };

    } // namespace philips_coffee_machine
} // namespace esphome
