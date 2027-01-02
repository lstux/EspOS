/* English: the source language. Every text of the screen interface is defined here; a language file only has to
 * redefine those that it translates (see ../eos_ui_text.h). A format string keeps its arguments, in the same order. */
#pragma once

/* Home and apps */
#ifndef TXT_TERMINAL
#define TXT_TERMINAL "Terminal"
#endif
#ifndef TXT_APPS
#define TXT_APPS "Apps"
#endif
#ifndef TXT_WIFI
#define TXT_WIFI "WiFi"
#endif
#ifndef TXT_SETTINGS
#define TXT_SETTINGS "Settings"
#endif
#ifndef TXT_FREE_KB
#define TXT_FREE_KB "%u KB free"
#endif
#ifndef TXT_NO_APPS
#define TXT_NO_APPS "No apps. Copy .elf or .bin files to /sd/bin or /data/bin."
#endif
#ifndef TXT_RUN_APP
#define TXT_RUN_APP "Run the app"
#endif
#ifndef TXT_RESTART_ON_APP
#define TXT_RESTART_ON_APP "Restart on the app"
#endif
#ifndef TXT_APP_REPLACES_OS
#define TXT_APP_REPLACES_OS "%s\n\nThis app replaces EspOS and restarts the board. The reset button brings back EspOS."
#endif
#ifndef TXT_WEB_PAGE_URL
#define TXT_WEB_PAGE_URL "Web page: http://%s"
#endif
#ifndef TXT_RECENT_APPS
#define TXT_RECENT_APPS "Recent apps"
#endif
#ifndef TXT_NO_RECENT_APPS
#define TXT_NO_RECENT_APPS "No recent apps"
#endif

/* Calculator and minesweeper */
#ifndef TXT_CALCULATOR
#define TXT_CALCULATOR "Calculator"
#endif
#ifndef TXT_DECIMAL_POINT
#define TXT_DECIMAL_POINT "."
#endif
#ifndef TXT_CALC_ERROR
#define TXT_CALC_ERROR "Error"
#endif
#ifndef TXT_MINES
#define TXT_MINES "Mines"
#endif
#ifndef TXT_MINES_LEVELS
#define TXT_MINES_LEVELS { "Easy", "Medium", "Hard" }
#endif
#ifndef TXT_MINES_WON
#define TXT_MINES_WON "Won!"
#endif
#ifndef TXT_MINES_LOST
#define TXT_MINES_LOST "Lost"
#endif

/* Music */
#ifndef TXT_MUSIC
#define TXT_MUSIC "Music"
#endif
#ifndef TXT_MUSIC_NONE
#define TXT_MUSIC_NONE "No MP3 or WAV file on the card or in /data"
#endif
#ifndef TXT_MUSIC_CHOOSE
#define TXT_MUSIC_CHOOSE "Choose a file"
#endif
#ifndef TXT_MUSIC_CANNOT
#define TXT_MUSIC_CANNOT "Cannot play this file"
#endif

/* Radio */
#ifndef TXT_RADIO
#define TXT_RADIO "Radio"
#endif
#ifndef TXT_RADIO_CHOOSE
#define TXT_RADIO_CHOOSE "Choose a station"
#endif
#ifndef TXT_RADIO_CONNECTING
#define TXT_RADIO_CONNECTING "Connecting..."
#endif
#ifndef TXT_RADIO_LIVE
#define TXT_RADIO_LIVE "Live"
#endif
#ifndef TXT_RADIO_LOST
#define TXT_RADIO_LOST "No answer, or connection lost"
#endif
#ifndef TXT_RADIO_FORMAT
#define TXT_RADIO_FORMAT "This format cannot be played"
#endif

#ifndef TXT_AUDIO
#define TXT_AUDIO "Audio"
#endif
#ifndef TXT_MEDIA_NOTHING
#define TXT_MEDIA_NOTHING "Choose something to hear"
#endif

/* Alarm clock */
#ifndef TXT_ALARM
#define TXT_ALARM "Alarm"
#endif
#ifndef TXT_ALARM_ON
#define TXT_ALARM_ON "Alarm on"
#endif
#ifndef TXT_ALARM_OFF
#define TXT_ALARM_OFF "Alarm off"
#endif
#ifndef TXT_ALARM_SNOOZE
#define TXT_ALARM_SNOOZE "9 more minutes"
#endif
#ifndef TXT_ALARM_STOP
#define TXT_ALARM_STOP "Stop"
#endif
#ifndef TXT_ALARM_TRY
#define TXT_ALARM_TRY "Try"
#endif
#ifndef TXT_ALARM_SOUND
#define TXT_ALARM_SOUND "Alarm sound"
#endif
#ifndef TXT_ALARM_BEEPS
#define TXT_ALARM_BEEPS "Beeps"
#endif
#ifndef TXT_ALARM_NO_CLOCK
#define TXT_ALARM_NO_CLOCK "The time is not known"
#endif
#ifndef TXT_ALARM_IN
#define TXT_ALARM_IN "Rings in %d d %d h %d min"
#endif
#ifndef TXT_ALARM_DAYS
#define TXT_ALARM_DAYS { "Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun" }
#endif

/* Weather */
#ifndef TXT_WEATHER
#define TXT_WEATHER "Weather"
#endif
#ifndef TXT_WEATHER_TOWN
#define TXT_WEATHER_TOWN "Change town"
#endif
#ifndef TXT_WEATHER_TYPE
#define TXT_WEATHER_TYPE "Name of the town"
#endif
#ifndef TXT_WEATHER_LOADING
#define TXT_WEATHER_LOADING "Loading..."
#endif
#ifndef TXT_WEATHER_FAILED
#define TXT_WEATHER_FAILED "The weather could not be read. Check the Wi-Fi."
#endif
#ifndef TXT_WEATHER_NONE
#define TXT_WEATHER_NONE "No town of that name"
#endif
#ifndef TXT_WEATHER_FELT
#define TXT_WEATHER_FELT "Feels like"
#endif
#ifndef TXT_WEATHER_WIND
#define TXT_WEATHER_WIND "Wind"
#endif
#ifndef TXT_WEATHER_HUMIDITY
#define TXT_WEATHER_HUMIDITY "Humidity"
#endif
#ifndef TXT_WEATHER_TODAY
#define TXT_WEATHER_TODAY "Today"
#endif
#ifndef TXT_WEATHER_RAIN
#define TXT_WEATHER_RAIN "Rain"
#endif
#ifndef TXT_WEATHER_SOURCE
#define TXT_WEATHER_SOURCE "Data:"
#endif
#ifndef TXT_WEATHER_LANGUAGE
#define TXT_WEATHER_LANGUAGE "en"
#endif
#ifndef TXT_SKY_CLEAR
#define TXT_SKY_CLEAR "Clear"
#endif
#ifndef TXT_SKY_PARTLY
#define TXT_SKY_PARTLY "Partly cloudy"
#endif
#ifndef TXT_SKY_CLOUDY
#define TXT_SKY_CLOUDY "Cloudy"
#endif
#ifndef TXT_SKY_FOG
#define TXT_SKY_FOG "Fog"
#endif
#ifndef TXT_SKY_DRIZZLE
#define TXT_SKY_DRIZZLE "Drizzle"
#endif
#ifndef TXT_SKY_RAIN
#define TXT_SKY_RAIN "Rain"
#endif
#ifndef TXT_SKY_SNOW
#define TXT_SKY_SNOW "Snow"
#endif
#ifndef TXT_SKY_STORM
#define TXT_SKY_STORM "Thunderstorm"
#endif

/* Home: the machine */
#ifndef TXT_SYSTEM_MB
#define TXT_SYSTEM_MB "%u MB"
#endif
#ifndef TXT_SYSTEM_GB
#define TXT_SYSTEM_GB "%u GB"
#endif
#ifndef TXT_SYSTEM_FREE_KB
#define TXT_SYSTEM_FREE_KB "%u / %u KB free"
#endif
#ifndef TXT_SYSTEM_FREE_MB
#define TXT_SYSTEM_FREE_MB "%u / %u MB free"
#endif
#ifndef TXT_SYSTEM_FREE_GB
#define TXT_SYSTEM_FREE_GB "%u.%u / %u.%u GB free"
#endif
#ifndef TXT_SYSTEM_DATA
#define TXT_SYSTEM_DATA "Internal"
#endif
#ifndef TXT_SYSTEM_SD
#define TXT_SYSTEM_SD "SD card"
#endif

/* Home: moving the icons */
#ifndef TXT_PLACES_ALL
#define TXT_PLACES_ALL "Show all"
#endif
#ifndef TXT_PLACES_BIN
#define TXT_PLACES_BIN "Bin"
#endif
#ifndef TXT_PLACES_DONE
#define TXT_PLACES_DONE "Done"
#endif
#ifndef TXT_PLACES_REMOVE
#define TXT_PLACES_REMOVE "Uninstall %s?"
#endif
#ifndef TXT_PLACES_CANCEL
#define TXT_PLACES_CANCEL "Cancel"
#endif
#ifndef TXT_PLACES_YES
#define TXT_PLACES_YES "Uninstall"
#endif

/* Store */
#ifndef TXT_STORE
#define TXT_STORE "Store"
#endif
#ifndef TXT_STORE_LOADING
#define TXT_STORE_LOADING "Reading the catalog..."
#endif
#ifndef TXT_STORE_NONE
#define TXT_STORE_NONE "No app offered for this board"
#endif
#ifndef TXT_STORE_OLD_SYSTEM
#define TXT_STORE_OLD_SYSTEM "These apps need a newer EspOS"
#endif
#ifndef TXT_STORE_DAMAGED
#define TXT_STORE_DAMAGED "What was received is not what the catalog says"
#endif
#ifndef TXT_STORE_FAILED
#define TXT_STORE_FAILED "No answer. Check the Wi-Fi."
#endif
#ifndef TXT_STORE_AGAIN
#define TXT_STORE_AGAIN "Try again"
#endif
#ifndef TXT_STORE_INSTALL
#define TXT_STORE_INSTALL "Install"
#endif
#ifndef TXT_STORE_UPDATE
#define TXT_STORE_UPDATE "Update"
#endif
#ifndef TXT_STORE_OPEN
#define TXT_STORE_OPEN "Open"
#endif
#ifndef TXT_STORE_REMOVE
#define TXT_STORE_REMOVE "Uninstall"
#endif
#ifndef TXT_STORE_INSTALLING
#define TXT_STORE_INSTALLING "Installing..."
#endif
#ifndef TXT_STORE_REMOVING
#define TXT_STORE_REMOVING "Removing..."
#endif

/* Start */
#ifndef TXT_BOOT_APPS
#define TXT_BOOT_APPS "Apps"
#endif
#ifndef TXT_BOOT_WIFI
#define TXT_BOOT_WIFI "Wi-Fi"
#endif
#ifndef TXT_BOOT_SERVICES
#define TXT_BOOT_SERVICES "Network and web page"
#endif
#ifndef TXT_BOOT_INTERFACE
#define TXT_BOOT_INTERFACE "Interface"
#endif

/* Podcasts */
#ifndef TXT_PODCASTS
#define TXT_PODCASTS "Podcasts"
#endif
#ifndef TXT_PODCASTS_RESUME
#define TXT_PODCASTS_RESUME "resumes at"
#endif
#ifndef TXT_PODCASTS_LOADING
#define TXT_PODCASTS_LOADING "Loading..."
#endif
#ifndef TXT_PODCASTS_FAILED
#define TXT_PODCASTS_FAILED "The feed could not be read"
#endif

/* Pictures */
#ifndef TXT_IMAGES
#define TXT_IMAGES "Pictures"
#endif
#ifndef TXT_IMAGES_NONE
#define TXT_IMAGES_NONE "No JPEG or BMP picture on the card or in /data"
#endif
#ifndef TXT_IMAGES_LOADING
#define TXT_IMAGES_LOADING "Loading..."
#endif
#ifndef TXT_IMAGES_CANNOT
#define TXT_IMAGES_CANNOT "Cannot show this picture"
#endif

/* Paint */
#ifndef TXT_PAINT
#define TXT_PAINT "Paint"
#endif
#ifndef TXT_PAINT_ERASER
#define TXT_PAINT_ERASER "Eraser"
#endif
#ifndef TXT_PAINT_UNDO
#define TXT_PAINT_UNDO "Undo"
#endif
#ifndef TXT_PAINT_CLEAR
#define TXT_PAINT_CLEAR "Clear"
#endif
#ifndef TXT_PAINT_SAVE
#define TXT_PAINT_SAVE "Save"
#endif
#ifndef TXT_PAINT_SAVED
#define TXT_PAINT_SAVED "Saved in %s"
#endif
#ifndef TXT_PAINT_NOT_SAVED
#define TXT_PAINT_NOT_SAVED "Not saved: no room left, or no folder"
#endif
#ifndef TXT_PAINT_NO_MEMORY
#define TXT_PAINT_NO_MEMORY "Not enough memory"
#endif

/* Settings */
#ifndef TXT_VOLUME
#define TXT_VOLUME "Volume"
#endif
#ifndef TXT_BOARD
#define TXT_BOARD "Board"
#endif
#ifndef TXT_CHIP
#define TXT_CHIP "Chip"
#endif
#ifndef TXT_CHIP_REV
#define TXT_CHIP_REV "%s, rev. %d.%d"
#endif
#ifndef TXT_KB
#define TXT_KB "%u KB"
#endif
#ifndef TXT_MB
#define TXT_MB "%u MB"
#endif
#ifndef TXT_FREE_RAM
#define TXT_FREE_RAM "Free RAM"
#endif
#ifndef TXT_APP_CODE
#define TXT_APP_CODE "App code"
#endif
#ifndef TXT_AT_MOST_KB
#define TXT_AT_MOST_KB "%u KB at most"
#endif
#ifndef TXT_FACE
#define TXT_FACE "Face"
#endif
#ifndef TXT_FACE_NAMES
#define TXT_FACE_NAMES { "none", "keyboard", "calculator", "gamepad" }
#endif
#ifndef TXT_DISK_FREE
#define TXT_DISK_FREE "%u MB free of %u"
#endif
#ifndef TXT_WEB_PAGE
#define TXT_WEB_PAGE "Web page"
#endif
#ifndef TXT_NETWORK
#define TXT_NETWORK "Network"
#endif
#ifndef TXT_ACCOUNT
#define TXT_ACCOUNT "Account"
#endif
#ifndef TXT_PASSWORD
#define TXT_PASSWORD "Password"
#endif
#ifndef TXT_ABOUT_TITLE
#define TXT_ABOUT_TITLE "About the board"
#endif
#ifndef TXT_ABOUT_HINT
#define TXT_ABOUT_HINT "Memory, web page and password"
#endif
#ifndef TXT_NAME_RULES
#define TXT_NAME_RULES "1 to 32 letters without accents, digits or hyphens."
#endif
#ifndef TXT_NAME_HINT
#define TXT_NAME_HINT "Name of the board on the network, without \".local\""
#endif
#ifndef TXT_NAME_TITLE
#define TXT_NAME_TITLE "Board name"
#endif
#ifndef TXT_BRIGHTNESS
#define TXT_BRIGHTNESS "Brightness"
#endif
#ifndef TXT_COLOURS
#define TXT_COLOURS "Colours"
#endif
#ifndef TXT_COLOUR_NAMES
#define TXT_COLOUR_NAMES { "Green", "Blue", "Purple", "Pink", "Red", "Orange", "Yellow", "Grey" }
#endif
#ifndef TXT_LIGHT_BACKGROUND
#define TXT_LIGHT_BACKGROUND "Light background"
#endif
#ifndef TXT_DARK_BACKGROUND
#define TXT_DARK_BACKGROUND "Dark background"
#endif
#ifndef TXT_COLOUR_SUMMARY_LIGHT
#define TXT_COLOUR_SUMMARY_LIGHT "%s, light background"
#endif
#ifndef TXT_COLOUR_SUMMARY_DARK
#define TXT_COLOUR_SUMMARY_DARK "%s, dark background"
#endif
#ifndef TXT_ORIENTATION
#define TXT_ORIENTATION "Orientation"
#endif
#ifndef TXT_LANDSCAPE
#define TXT_LANDSCAPE "Landscape"
#endif
#ifndef TXT_PORTRAIT
#define TXT_PORTRAIT "Portrait"
#endif
#ifndef TXT_ORIENTATION_HINT
#define TXT_ORIENTATION_HINT "The board restarts to turn the screen."
#endif
#ifndef TXT_ORIENTATION_UNSAVED
#define TXT_ORIENTATION_UNSAVED "The board restarts to turn the screen. Save or discard the changes to this file first:\n%s"
#endif
#ifndef TXT_GPIO_SUMMARY
#define TXT_GPIO_SUMMARY "Inputs, outputs and PWM"
#endif
#ifndef TXT_GPIO_HINT
#define TXT_GPIO_HINT "The free pins. A restart releases them all."
#endif
#ifndef TXT_GPIO_BUSY
#define TXT_GPIO_BUSY "Used by the board"
#endif
#ifndef TXT_GPIO_FREE
#define TXT_GPIO_FREE "Free"
#endif
#ifndef TXT_GPIO_FREE_INPUT_ONLY
#define TXT_GPIO_FREE_INPUT_ONLY "Free, input only"
#endif
#ifndef TXT_GPIO_INPUT
#define TXT_GPIO_INPUT "Input"
#endif
#ifndef TXT_GPIO_PULL_UP
#define TXT_GPIO_PULL_UP "Pull-up input"
#endif
#ifndef TXT_GPIO_PULL_DOWN
#define TXT_GPIO_PULL_DOWN "Pull-down input"
#endif
#ifndef TXT_GPIO_OUTPUT
#define TXT_GPIO_OUTPUT "Output"
#endif
#ifndef TXT_GPIO_OUTPUT_HIGH
#define TXT_GPIO_OUTPUT_HIGH "Output, high"
#endif
#ifndef TXT_GPIO_OUTPUT_LOW
#define TXT_GPIO_OUTPUT_LOW "Output, low"
#endif
#ifndef TXT_GPIO_RELEASE
#define TXT_GPIO_RELEASE "Release"
#endif
#ifndef TXT_GPIO_HIGH
#define TXT_GPIO_HIGH "high"
#endif
#ifndef TXT_GPIO_LOW
#define TXT_GPIO_LOW "low"
#endif
#ifndef TXT_GPIO_LEVEL
#define TXT_GPIO_LEVEL "%s: %s"
#endif
#ifndef TXT_GPIO_PWM_STATE
#define TXT_GPIO_PWM_STATE "PWM %g %% at %u Hz"
#endif
#ifndef TXT_GPIO_DUTY
#define TXT_GPIO_DUTY "Duty"
#endif
#ifndef TXT_GPIO_FREQUENCY
#define TXT_GPIO_FREQUENCY "Frequency"
#endif
#ifndef TXT_GPIO_DUTY_HINT
#define TXT_GPIO_DUTY_HINT "From 0 to 100 %"
#endif
#ifndef TXT_GPIO_FREQUENCY_HINT
#define TXT_GPIO_FREQUENCY_HINT "From 10 to 40000 Hz"
#endif
#ifndef TXT_GPIO_TOO_MANY_PWM
#define TXT_GPIO_TOO_MANY_PWM "Too many PWM pins or frequencies. Release one."
#endif
#ifndef TXT_GPIO_BAD_PWM
#define TXT_GPIO_BAD_PWM "Not possible: the duty goes from 0 to 100 %, the frequency from 10 to 40000 Hz."
#endif
#ifndef TXT_CALIBRATE
#define TXT_CALIBRATE "Calibrate the touch screen"
#endif
#ifndef TXT_TOUCH_CROSSES
#define TXT_TOUCH_CROSSES "Touch the centre of each cross"
#endif
#ifndef TXT_TOUCH_CROSSES_AGAIN
#define TXT_TOUCH_CROSSES_AGAIN "That did not work. Touch each cross again."
#endif
#ifndef TXT_POWER_OFF
#define TXT_POWER_OFF "Turn off"
#endif

/* WiFi */
#ifndef TXT_SEARCHING
#define TXT_SEARCHING "Searching..."
#endif
#ifndef TXT_SEARCH
#define TXT_SEARCH "Search"
#endif
#ifndef TXT_NO_NETWORK_FOUND
#define TXT_NO_NETWORK_FOUND "No network found."
#endif
#ifndef TXT_SCAN_FAILED
#define TXT_SCAN_FAILED "The search failed. Try again in a few seconds."
#endif
#ifndef TXT_FORGET_NETWORK
#define TXT_FORGET_NETWORK "Forget this network"
#endif
#ifndef TXT_SECURED
#define TXT_SECURED "Secured"
#endif
#ifndef TXT_OPEN
#define TXT_OPEN "Open"
#endif
#ifndef TXT_PASSWORD_TOO_SHORT
#define TXT_PASSWORD_TOO_SHORT "The password must have at least 8 characters."
#endif
#ifndef TXT_PASSWORD_OF
#define TXT_PASSWORD_OF "Password of \"%s\""
#endif
#ifndef TXT_CONNECTED_TO
#define TXT_CONNECTED_TO "Connected to \"%s\"\nAddress: %s"
#endif
#ifndef TXT_CONNECTING_TO
#define TXT_CONNECTING_TO "Connecting to \"%s\"%s"
#endif
#ifndef TXT_CONNECTING_FAILED
#define TXT_CONNECTING_FAILED ": failed, trying again"
#endif
#ifndef TXT_NO_SAVED_NETWORK
#define TXT_NO_SAVED_NETWORK "No saved network"
#endif
#ifndef TXT_BOARD_NETWORK
#define TXT_BOARD_NETWORK "\nBoard network: %s"
#endif
#ifndef TXT_CONNECTING
#define TXT_CONNECTING "Connecting..."
#endif
#ifndef TXT_OFFLINE
#define TXT_OFFLINE "Offline"
#endif
#ifndef TXT_NO_TERMINAL_MEMORY
#define TXT_NO_TERMINAL_MEMORY "Not enough memory for the terminal.\n"
#endif
#ifndef TXT_TERMINAL_GREETING
#define TXT_TERMINAL_GREETING "EspOS %s. Type help for commands.\n"
#endif

/* Bluetooth */
#ifndef TXT_BT_ONE_CONNECTED
#define TXT_BT_ONE_CONNECTED "%d device connected"
#endif
#ifndef TXT_BT_MANY_CONNECTED
#define TXT_BT_MANY_CONNECTED "%d devices connected"
#endif
#ifndef TXT_BT_NONE_CONNECTED
#define TXT_BT_NONE_CONNECTED "No device connected"
#endif
#ifndef TXT_BT_OFF
#define TXT_BT_OFF "Off"
#endif
#ifndef TXT_GAMEPAD
#define TXT_GAMEPAD "Gamepad"
#endif
#ifndef TXT_KEYBOARD
#define TXT_KEYBOARD "Keyboard"
#endif
#ifndef TXT_MOUSE
#define TXT_MOUSE "Mouse"
#endif
#ifndef TXT_DEVICE
#define TXT_DEVICE "Device"
#endif
#ifndef TXT_NO_NAME
#define TXT_NO_NAME "No name"
#endif
#ifndef TXT_BT_CONNECTED
#define TXT_BT_CONNECTED "Connected"
#endif
#ifndef TXT_BT_RECONNECTS
#define TXT_BT_RECONNECTS "Connects by itself when it is on"
#endif
#ifndef TXT_BT_FORGET
#define TXT_BT_FORGET "Forget this device"
#endif
#ifndef TXT_BT_FULL
#define TXT_BT_FULL "Four devices are already saved. Forget one to add another."
#endif
#ifndef TXT_BT_NONE_FOUND
#define TXT_BT_NONE_FOUND "No device found. Put it in pairing mode, then search again."
#endif
#ifndef TXT_BT_ERR_NO_ANSWER
#define TXT_BT_ERR_NO_ANSWER "The device does not answer."
#endif
#ifndef TXT_BT_ERR_PAIRING
#define TXT_BT_ERR_PAIRING "Pairing failed. Put the device back in pairing mode."
#endif
#ifndef TXT_BT_ERR_NOT_INPUT
#define TXT_BT_ERR_NOT_INPUT "This is neither a keyboard, nor a mouse, nor a gamepad."
#endif
#ifndef TXT_BT_USES_MEMORY
#define TXT_BT_USES_MEMORY "Bluetooth takes memory from the apps. Changing it restarts the board."
#endif
#ifndef TXT_BT_ENABLE
#define TXT_BT_ENABLE "Enable and restart"
#endif
#ifndef TXT_BT_DISABLE
#define TXT_BT_DISABLE "Disable and restart"
#endif
#ifndef TXT_BT_THE_DEVICE
#define TXT_BT_THE_DEVICE "the device"
#endif
#ifndef TXT_BT_TYPE_PASSKEY
#define TXT_BT_TYPE_PASSKEY "Type %06u on \"%s\", then Enter"
#endif
#ifndef TXT_BT_CONNECTING
#define TXT_BT_CONNECTING "Connecting to \"%s\"..."
#endif
#ifndef TXT_BT_STATE_CONNECTED
#define TXT_BT_STATE_CONNECTED "connected"
#endif
#ifndef TXT_BT_STATE_ABSENT
#define TXT_BT_STATE_ABSENT "absent"
#endif
#ifndef TXT_BT_BATTERY
#define TXT_BT_BATTERY ", battery %d %%"
#endif
#ifndef TXT_BT_SEARCH_DEVICE
#define TXT_BT_SEARCH_DEVICE "Search for a device"
#endif

/* Files and text editor */
#ifndef TXT_FILES
#define TXT_FILES "Files"
#endif
#ifndef TXT_NEW_FILE
#define TXT_NEW_FILE "New text file"
#endif
#ifndef TXT_NEW_FILE_HINT
#define TXT_NEW_FILE_HINT "Name of the file, for example notes.txt"
#endif
#ifndef TXT_NEW_FILE_RULES
#define TXT_NEW_FILE_RULES "This name is too long, or contains a \"/\"."
#endif
#ifndef TXT_EMPTY_FOLDER
#define TXT_EMPTY_FOLDER "Empty folder"
#endif
#ifndef TXT_PREVIOUS_FILES
#define TXT_PREVIOUS_FILES "Previous files"
#endif
#ifndef TXT_NEXT_FILES
#define TXT_NEXT_FILES "Next files"
#endif
#ifndef TXT_TOO_MANY_FILES
#define TXT_TOO_MANY_FILES "Only the first %d are shown."
#endif
#ifndef TXT_NO_FILES_MEMORY
#define TXT_NO_FILES_MEMORY "Not enough memory to list the files."
#endif
#ifndef TXT_SAVED
#define TXT_SAVED "Saved"
#endif
#ifndef TXT_NOT_SAVED
#define TXT_NOT_SAVED "Not saved: disk full, or file in use?"
#endif
#ifndef TXT_UNSAVED
#define TXT_UNSAVED "Unsaved changes"
#endif
#ifndef TXT_SAVE_AND_CLOSE
#define TXT_SAVE_AND_CLOSE "Save and close"
#endif
#ifndef TXT_DISCARD
#define TXT_DISCARD "Discard the changes"
#endif
#ifndef TXT_KEEP_EDITING
#define TXT_KEEP_EDITING "Keep editing"
#endif
#ifndef TXT_EDIT_TOO_LARGE
#define TXT_EDIT_TOO_LARGE "This file is too large for the screen (%d KB at most). The web page can edit it."
#endif
#ifndef TXT_EDIT_NOT_TEXT
#define TXT_EDIT_NOT_TEXT "This is not a text file (UTF-8)."
#endif
#ifndef TXT_EDIT_NO_MEMORY
#define TXT_EDIT_NO_MEMORY "Not enough free memory to open this file."
#endif
#ifndef TXT_EDIT_UNREADABLE
#define TXT_EDIT_UNREADABLE "This file cannot be read."
#endif
#ifndef TXT_EDIT_FULL
#define TXT_EDIT_FULL "No room for more text"
#endif

/* Date of the home screen: DAY_NAMES from Sunday, MONTH_NAMES from January; TXT_DATE(out, size, day name, day of the month, month name) */
#ifndef TXT_DAY_NAMES
#define TXT_DAY_NAMES { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" }
#define TXT_MONTH_NAMES { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" }
#define TXT_DATE(out, size, day_name, day, month_name) snprintf(out, size, "%s, %s %d", day_name, month_name, day)
#endif
