# Project Instructions

## Tech Stack
| Layer | Technology |
|-------|-----------|
| Language | C++ |
| Framework | Arduino / ESP-IDF |
| Hardware | ESP32-P4 (Main), ESP32-C6 (BLE), Si24R1 (2.4GHz RF) |
| Build System | PlatformIO |

## Code Style
- **File naming**: PascalCase for driver classes (`Si24R1.cpp`), camelCase or snake_case for utilities (`bleControl.cpp`, `main.cpp`).
- **Variables**: `snake_case` for local variables, `g_` prefix for global variables (`g_print_mutex`, `g_tx_queue`).
- **Types**: `PascalCase` with `_t` suffix for structs and typedefs (`RF_Packet_t`, `ImuDataFrame_t`).
- **Concurrency**: Use FreeRTOS `SemaphoreHandle_t` and custom `CtrlQueue` for cross-task communication.

## Testing & Compilation
- Run build: `pio run` or use PlatformIO extension in VSCode.
- Upload: `pio run --target upload`

## Project Structure
- `src/`: Contains all application logic, drivers (`Si24R1.cpp`), BLE control (`bleControl.cpp`), and main entry point (`main.cpp`).
- `include/`: (Empty) Header files are currently co-located with `.cpp` files in `src/`.
- `platformio.ini`: PlatformIO build configuration.

## Conventions
- **Error/Debug Logging**: Uses a global print mutex (`g_print_mutex`) to prevent UART collisions when printing from multiple FreeRTOS tasks.
- **BLE Communication**: Dedicated UUIDs for Control, Status, and Data Stream characteristics. Notify is used for sending data to the Flutter app.
