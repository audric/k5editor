// Settings a new Fusion v7.0 image starts with (blankImage): {setting id, value}. A list value
// is the position in the setting's options. Where the firmware has a default of its own for an
// unset value (SETTINGS_InitEEPROM in its settings.c), that is the value used here.
// Radio
{"squelch", 1},
{"rx_mode", 0},                             // MAIN ONLY
{"TX_VFO", 0},                              // A
{"tot", 11},                                // 1 min
{"set_pwr", 6},                             // 5W
{"mic_gain", 4},                            // +16.0dB
{"vox", 0},                                 // OFF
{"roger_beep", 0},                          // OFF
{"ste", false},
{"rp_ste", 0},                              // OFF
{"set_nfm", 0},                             // NARROW
{"set_ptt", 0},                             // CLASSIC
{"set_tot", 0},                             // OFF
{"set_eot", 0},                             // OFF
{"call_channel", 0},                        // Channel M1
{"battery_save", 4},                        // 1:4
{"Battery_type", 0},                        // 1600 mAh K5
{"set_rxa_fm", 0},                          // FLAT
{"set_rxa_am", 0},                          // SHARP
{"set_rxg", 1},                             // ON
// Display and sound
{"channel_display_mode", 3},                // Name + frequency
{"welcome_mode", 3},                        // Battery voltage (VOLTAGE)
{"logo1", "QUANSHENG"},
{"logo2", "UV-K5"},
{"battery_text", 0},                        // NONE
{"backlight_time", 12},                     // 1 min
{"backlight_min", 0},
{"backlight_max", 10},
{"backlight_on_TX_RX", 0},                  // OFF
{"set_contrast", 10},
{"set_inv", 0},                             // OFF
{"set_met", 0},                             // TINY
{"set_gui", 0},                             // TINY
{"set_fnt", 0},                             // NORMAL / TERMINUS
{"set_sav", 0},                             // OFF
{"mic_bar", true},
{"button_beep", false},
// Keys and lock
{"key1_shortpress_action", 3},              // MONITOR
{"key1_longpress_action", 0},               // NONE
{"key2_shortpress_action", 4},              // SCAN
{"key2_longpress_action", 0},               // NONE
{"keyM_longpress_action", 0},               // NONE
{"key_lock", false},
{"auto_keypad_lock", 0},                    // OFF
{"set_lck", 0},                             // KEYS
{"set_key", 0},                             // MENU
{"set_menu_lock", 0},                       // OFF
{"set_tmr", 0},                             // OFF
{"set_off_tmr", 0},                         // OFF
{"set_nav", 1},                             // UP/DOWN (UV-K5 V3)
// Scanning
{"scan_resume_mode", 14},                   // CARRIER 3.50 s
{"set_scn", 0},                             // NORMAL
{"slDef", 0},                               // List 1
{"slPriorEnab", false},
{"slPriorCh1", 0},                          // None
{"slPriorCh2", 0},                          // None
// DTMF
{"dtmf_dtmf_up_code", "12345"},
{"dtmf_dtmf_down_code", "54321"},
{"dtmf_side_tone", true},
{"live_DTMF_decoder", false},
{"dtmf_preload_time", 300},
{"dtmf_first_code_persist_time", 100},
{"dtmf_hash_persist_time", 100},
{"dtmf_code_persist_time", 100},
{"dtmf_code_interval_time", 100},
// Unlock
{"int_flock", 0},                           // DEFAULT+ (137-174, 400-470)
{"int_350en", false},
