# Project Instructions

## Tech Stack
- **Frontend**: Flutter (Dart SDK ^3.9.0)
- **Backend**: Node.js, Express, PostgreSQL (pg), JWT, TensorFlow.js (@tensorflow/tfjs)
- **Embedded**: C/C++ (ESP32, STM32)

## Code Style
- **Dart/Flutter**: snake_case for file names (e.g., `home_page.dart`), PascalCase for classes.
- **Node.js**: camelCase for file names (e.g., `authRoutes.js`, `modelService.js`).

## Testing
- Could not determine a clear standard test runner across the project. Flutter typically uses `flutter test`. 

## Build & Run
- **Frontend (Flutter)** (in `flutter/flutterdemo/`): 
  - Dev: `flutter run`
- **Backend (Node.js)** (in `flutter/node_backend/`):
  - Dev: `npm run dev` (uses nodemon)
  - Start: `npm start`
- **Database**:
  - Likely managed via `docker-compose.yml` located in `flutter/node_backend/`.

## Project Structure
- `flutter/flutterdemo/` → Flutter frontend application.
- `flutter/node_backend/` → Node.js / Express API backend serving auth, sports, and user data.
- `Sensor-Matrix/` → ESP32 and STM32 embedded code for IoT devices/hardware integrations.
- `Models/` → Machine learning models and data cleaning scripts.
- `Docs/` → Project documentation.

## Conventions
- **Git Commit Workflow** (per `README.md`):
  - `feat`: New feature
  - `fix`: Bug fix
  - `docs`: Documentation update
  - `style`: Formatting changes (no logic affected)
  - `refactor`: Code refactoring
  - `test`: Testing
  - `chore`: Tooling / dependency updates
  - `perf`, `ci`, `build`, `wip`, `release`, `merge`, `revert`
- **Error Handling**: standard `try/catch` with logging (`console.error`, `console.warn`) commonly used in backend services.
