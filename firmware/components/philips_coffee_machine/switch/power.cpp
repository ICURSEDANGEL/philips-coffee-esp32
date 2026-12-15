#include "esphome/core/log.h"
#include "power.h"
#include "../events.h"

namespace esphome
{
    namespace philips_coffee_machine
    {
        namespace philips_power_switch
        {

            static const char *TAG = "philips_power_switch";

            void Power::setup()
            {
            }

            void Power::loop()
            {
                if (!should_power_trip_)
                    return;
                const uint32_t now = millis();
                if (talking_ && now - talking_since_ >= DISPLAY_STABLE_TIME)
                {
                    ESP_LOGI(TAG, "Display is on (after %u power trip(s))", (unsigned) power_trip_count_);
                    should_power_trip_ = false;
                    pending_settings_ = nullptr;
                    return;
                }
                // settings mode: send it a few times
                if (pending_settings_ != nullptr && talking_ && settings_sends_ < 4 && now - settings_sent_at_ >= 300)
                    send_pending_settings_();
                if ((int32_t)(now - wake_deadline_) > 0)
                {
                    should_power_trip_ = false;
                    if (pending_settings_ != nullptr)
                        ESP_LOGW(TAG, "Settings mode did not open");
                    pending_settings_ = nullptr;
                    ESP_LOGE(TAG, "Display did not come back after %u power trips", (unsigned) power_trip_count_);
                    return;
                }
                const bool silent_long_enough = !talking_ && now - silent_since_ >= DISPLAY_SILENT_BEFORE_TRIP;
                if (silent_long_enough && (power_trip_count_ == 0 || now - last_power_trip_ >= DISPLAY_SILENT_BEFORE_TRIP))
                {
                    // Perform power trip (invert state twice)
                    ESP_LOGD(TAG, "Display power trip %u (%u ms off)", (unsigned) (power_trip_count_ + 1), (unsigned) power_trip_delay_);
                    record_event("Board restarted the display (power trip %u)", (unsigned) (power_trip_count_ + 1));
                    power_pin_->digital_write(!(*initial_state_));
                    delay(power_trip_delay_);
                    power_pin_->digital_write(*initial_state_);

                    last_power_trip_ = millis();
                    power_trip_count_++;
                }
            }

            void Power::write_state(bool state)
            {
                record_event("Board sent power %s%s", state ? "ON" : "OFF", state ? (cleaning_ ? " (with rinse)" : " (no rinse)") : "");
                if (state)
                {
                    send_power_on_();
                    // send it again shortly after, works better
                    if (power_on_repeat_delay_ > 0)
                        this->set_timeout("power_on_repeat", power_on_repeat_delay_, [this]()
                                          { send_power_on_(); });
                }
                else
                {
                    // cancel anything left from power on
                    this->cancel_timeout("power_on_repeat");
                    pending_settings_ = nullptr;
                    if (should_power_trip_)
                        ESP_LOGD(TAG, "Power off: display wake cancelled");
                    should_power_trip_ = false;

                    // Send power off message
                    for (unsigned int i = 0; i <= power_message_repetitions_; i++)
                        mainboard_uart_->write_array(command_power_off);
                    mainboard_uart_->flush();
                }

                // The state will be published once the display starts sending messages
            }

            void Power::open_settings(uint8_t mode)
            {
#ifdef PHILIPS_HAS_SETTINGS_MODES
                const std::vector<uint8_t> *message = nullptr;
                switch (mode)
                {
                case 4: message = &command_settings_temperature; break;
                case 5: message = &command_settings_water_hardness; break;
                case 6: message = &command_settings_factory_reset; break;
                case 7: message = &command_settings_beeps; break;
                case 8: message = &command_settings_aquaclean_reminders; break;
                case 9: message = &command_settings_standby; break;
                }
                if (message == nullptr)
                {
                    ESP_LOGW(TAG, "Unknown settings mode %u", (unsigned) mode);
                    return;
                }
                if (this->state || talking_)
                {
                    ESP_LOGW(TAG, "Settings mode %u not opened: the machine must be off", (unsigned) mode);
                    return;
                }
                // display has to be awake first, message is sent when it talks
                ESP_LOGI(TAG, "Opening settings mode %u", (unsigned) mode);
                record_event("Board opened settings mode %u", (unsigned) mode);
                pending_settings_ = message;
                settings_open_request = mode;
                settings_sends_ = 0;
                if (!should_power_trip_)
                    power_trip_count_ = 0;
                should_power_trip_ = true;
                wake_deadline_ = millis() + DISPLAY_WAKE_WINDOW;
                silent_since_ = millis() - DISPLAY_SILENT_BEFORE_TRIP;
#else
                ESP_LOGW(TAG, "Settings modes are only known for the EP3347");
#endif
            }

            void Power::send_pending_settings_()
            {
                if (pending_settings_ == nullptr)
                    return;
                for (int i = 0; i < 3; i++)
                    mainboard_uart_->write_array(*pending_settings_);
                // display can drop out while waking
                settings_open_request = (*pending_settings_)[2];
                mainboard_uart_->flush();
                settings_sent_at_ = millis();
                settings_sends_++;
                ESP_LOGD(TAG, "Settings mode message sent (%u)", (unsigned) settings_sends_);
            }

            void Power::send_power_on_()
            {
                {
                    // Send pre-power on message
                    for (unsigned int i = 0; i <= power_message_repetitions_; i++)
                        mainboard_uart_->write_array(command_pre_power_on);

                    // Send power on message
                    if (cleaning_)
                    {
                        // Send power on command with cleaning
                        for (unsigned int i = 0; i <= power_message_repetitions_; i++)
                            mainboard_uart_->write_array(command_power_with_cleaning);
                    }
                    else
                    {
                        // Send power on command without cleaning
                        for (unsigned int i = 0; i <= power_message_repetitions_; i++)
                            mainboard_uart_->write_array(command_power_without_cleaning);
                    }

                    mainboard_uart_->flush();

                    // Restart the display from the component loop until it stays on
                    if (!should_power_trip_)
                        power_trip_count_ = 0;
                    should_power_trip_ = true;
                    wake_deadline_ = millis() + DISPLAY_WAKE_WINDOW;
                    if (!talking_)
                        silent_since_ = millis() - DISPLAY_SILENT_BEFORE_TRIP; // trip right away
                }
            }

            void Power::dump_config()
            {
                ESP_LOGCONFIG(TAG, "Philips Coffee Machine Power Switch");
            }

            void Power::update_state(bool state)
            {
                // Track display activity for the wake logic in loop()
                if (state != talking_)
                {
                    talking_ = state;
                    if (state)
                    {
                        talking_since_ = millis();
                        if (pending_settings_ != nullptr)
                        {
                            settings_sends_ = 0; // fresh wake: send again
                            send_pending_settings_();
                        }
                    }
                    else
                        silent_since_ = millis();
                }

                if (this->state != state)
                    publish_state(state);
            }

        } // namespace philips_power_switch
    }     // namespace philips_coffee_machine
} // namespace esphome