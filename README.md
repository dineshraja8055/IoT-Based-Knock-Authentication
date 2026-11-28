# ESP32 Smart Door Lock Using Two-Layer Knock Authentication

An IoT-based smart door-lock system using an ESP32, piezoelectric knock sensor, servo motor, and Telegram Bot integration.

The system provides two-layer authentication using a customizable knock pattern followed by a temporary One-Time Password (OTP) generated using the ESP32 hardware random-number generator.

## Features

- **Two-layer authentication:** Knock-pattern verification followed by OTP verification.
- **Customizable knock password:** Change the Layer 1 password remotely using Telegram.
- **Temporary OTP:** Generates a three-digit knock OTP for second-layer authentication.
- **Telegram integration:** Remotely monitor and control the door lock.
- **Remote locking and unlocking:** Control the servo using Telegram commands.
- **Automatic relocking:** Configure how long the door remains unlocked.
- **Manual knock-to-lock:** Lock the door by knocking on the sensor.
- **LED indications:** Green and red LEDs provide system feedback.
- **Buzzer alerts:** Audio feedback for authentication and lock operations.
- **FreeRTOS background task:** Telegram polling runs as a background task on ESP32 Core 0.

## Hardware Components

| Component | Purpose |
|---|---|
| ESP32 development board | Main controller |
| Piezoelectric sensor | Detects door knocks |
| Servo motor | Locks and unlocks the door |
| Green LED | Unlock indication |
| Red LED | Error indication |
| Buzzer | Audio feedback |
| Connecting wires | Circuit connections |
| External power supply | Hardware power, as required |

## Pin Configuration

| Component | ESP32 GPIO |
|---|---:|
| Piezoelectric sensor | GPIO 34 |
| Servo motor | GPIO 16 |
| Buzzer | GPIO 25 |
| Green LED | GPIO 26 |
| Red LED | GPIO 27 |

## Working Principle

### Layer 1: Knock Pattern Authentication

The piezoelectric sensor detects the knock sequence.

The default password is:

`1-1-2`

The system groups quick knocks into individual digits and compares the entered sequence with the stored password.

The Layer 1 password can be changed through Telegram without uploading the program again.

### Layer 2: Temporary OTP Authentication

After successful Layer 1 verification:

1. The ESP32 generates a random three-digit OTP.
2. The OTP is sent to the configured Telegram chat.
3. The user enters the OTP using knocks.
4. One knock represents digit `1`.
5. Two quick knocks represent digit `2`.
6. The OTP must be entered within 45 seconds.

If both authentication layers are successful, the door unlocks.

### Door Lock Operation

- Servo angle 0°: Locked.
- Servo angle 85°: Unlocked.
- The door can be locked through Telegram or by knocking after unlocking.
- Automatic relocking can also be configured.

## Telegram Commands

| Command | Function |
|---|---|
| `/start` | Start the bot and display help |
| `/help` | Display available commands |
| `/open` | Unlock the door |
| `/open 10` | Unlock the door with a 10-second timer |
| `/close` | Lock the door |
| `/lock` | Lock the door |
| `/setpattern 2-1-3` | Change Layer 1 knock password |
| `/pattern 2-1-3` | Alternative pattern-setting command |
| `/setopentime 20` | Set automatic relocking to 20 seconds |
| `/opentime 0` | Disable automatic relocking |
| `/buzzer off` | Disable buzzer |
| `/buzzer on` | Enable buzzer |
| `/mute` | Disable buzzer |
| `/unmute` | Enable buzzer |
| `/status` | Display current lock and system status |

## Software Requirements

- Arduino IDE
- ESP32 Arduino board package
- ESP32Servo library
- Wi-Fi network
- Telegram account
- Telegram Bot created using BotFather

The code also uses ESP32 Wi-Fi, HTTPS client, HTTP client, and FreeRTOS functionality.

## Configuration

Before uploading the program, configure your Wi-Fi and Telegram settings.

Replace the example values in the source code with your own private configuration:

- Wi-Fi SSID
- Wi-Fi password
- Telegram bot token
- Telegram chat ID

## Installation and Setup

1. Install Arduino IDE.
2. Install the ESP32 board package.
3. Install the ESP32Servo library.
4. Open the project `.ino` file.
5. Configure your private Wi-Fi and Telegram settings.
6. Select the correct ESP32 board and COM port.
7. Upload the program.
8. Open Serial Monitor at 115200 baud.
9. Connect to the configured Wi-Fi network.
10. Send `/start` to your Telegram bot.

## Important Limitations and Security Notes

- The generated OTP has only eight possible combinations because each of its three digits can be either 1 or 2.
- The Layer 1 pattern is stored in RAM and resets to its default after a restart.
- Telegram `/open` and `/unlock` commands bypass the two knock-authentication layers.
- The current HTTPS implementation disables certificate verification.
- Shared variables are accessed by tasks running on different ESP32 cores without explicit synchronization.
- The piezoelectric sensor input requires suitable electrical protection against voltage spikes.
- A hobby servo mechanism should not be treated as a certified physical security lock.

This project is an educational IoT and embedded-systems prototype. Additional security improvements are recommended before real-world deployment.

## Future Improvements

- Store custom knock passwords permanently using ESP32 Preferences.
- Increase OTP complexity.
- Improve Telegram user authentication.
- Enable HTTPS certificate validation.
- Add synchronization for shared FreeRTOS variables.
- Add a door-position sensor.
- Implement an authentication lockout mechanism.

## Project Objective

The objective of this project is to develop an IoT-based smart door-lock system that combines physical knock-pattern recognition, temporary OTP verification, embedded control, and remote Telegram communication.

**Technologies:** ESP32, Arduino IDE, Embedded C++, IoT, FreeRTOS, Telegram Bot API, Piezoelectric Sensor, Servo Motor.
## Hardware Components

The following image shows the hardware components used in this project.

![Hardware Components](hardware%20components.jpg)

## Circuit Diagram

The circuit diagram illustrates the connections between the ESP32 and the different hardware components.

![Circuit Diagram](circuit%20diagram.png)

## Project Setup

The following image shows the hardware setup of the IoT-based knock authentication system.

![Project Setup](project%20setup.png)
