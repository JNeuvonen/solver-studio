cmake_minimum_required(VERSION 3.24)
project(solver_studio VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(Qt6 6.4 REQUIRED COMPONENTS Core Gui Quick QuickControls2)
find_package(CUDAToolkit REQUIRED)
find_package(SQLite3 REQUIRED)

set(SOLVER_ENGINE_DIR "/home/jneuv/code/solver-engine" CACHE PATH "Path to solver-engine repository")
set(SOLVER_ENGINE_BUILD_DIR "${SOLVER_ENGINE_DIR}/build" CACHE PATH "Path to solver-engine build directory")

add_library(solver_engine_prebuilt STATIC IMPORTED)
set_target_properties(solver_engine_prebuilt PROPERTIES
  IMPORTED_LOCATION "${SOLVER_ENGINE_BUILD_DIR}/libsolver_engine.a"
  INTERFACE_INCLUDE_DIRECTORIES "${SOLVER_ENGINE_DIR}/include"
  INTERFACE_COMPILE_DEFINITIONS "SOLVER_HAS_CUDA=1"
)
target_link_libraries(solver_engine_prebuilt INTERFACE CUDA::cudart)

qt_add_executable(solver_studio
  src/main.cpp
  src/core/solve_snapshot.hpp
  src/core/poker_history_db.hpp
  src/core/poker_history_db.cpp
  src/core/solver_worker.hpp
  src/core/solver_worker.cpp
  src/analytics/hand_history.hpp
  src/analytics/hand_history.cpp
  src/models/combo_table_model.hpp
  src/models/combo_table_model.cpp
  src/models/hand_history_model.hpp
  src/models/hand_history_model.cpp
  src/models/preflop_analyzer_model.hpp
  src/models/preflop_analyzer_model.cpp
  src/models/plo4_explorer_model.hpp
  src/models/plo4_explorer_model.cpp
  src/models/trainer_model.hpp
  src/models/trainer_model.cpp
  src/models/range_editor.hpp
  src/models/range_editor.cpp
  src/models/range_presets.hpp
  src/models/range_presets.cpp
  src/models/studio_controller.hpp
  src/models/studio_controller.cpp
  src/scenegraph/nlhe_matrix_item.hpp
  src/scenegraph/nlhe_matrix_item.cpp
  src/scenegraph/range_picker_item.hpp
  src/scenegraph/range_picker_item.cpp
)

set_source_files_properties(qml/theme/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_qml_module(solver_studio
  URI SolverStudio
  VERSION 1.0
  QML_FILES
    qml/Main.qml
    qml/theme/Theme.qml
    qml/components/StyledButton.qml
    qml/components/CardBadge.qml
    qml/components/RangeSelectorDialog.qml
    qml/views/GameLauncherView.qml
    qml/views/TreeSetupView.qml
    qml/views/BrowserView.qml
    qml/views/PreflopView.qml
    qml/views/Plo4ExplorerView.qml
    qml/views/UnifiedExplorerView.qml
    qml/views/HandsView.qml
    qml/views/TrainerView.qml
)

target_include_directories(solver_studio PRIVATE src src/scenegraph)
target_link_libraries(solver_studio PRIVATE
  Qt6::Core
  Qt6::Gui
  Qt6::Quick
  Qt6::QuickControls2
  SQLite::SQLite3
  zstd
  solver_engine_prebuilt
)

target_compile_options(solver_studio PRIVATE -O3 -march=native -Wall -Wextra -Wpedantic)

enable_testing()
find_package(Qt6 6.4 REQUIRED COMPONENTS Test)

add_executable(test_studio
  tests/test_studio.cpp
  src/core/solve_snapshot.hpp
  src/core/poker_history_db.hpp
  src/core/poker_history_db.cpp
  src/core/solver_worker.hpp
  src/core/solver_worker.cpp
  src/analytics/hand_history.hpp
  src/analytics/hand_history.cpp
  src/models/combo_table_model.hpp
  src/models/combo_table_model.cpp
  src/models/hand_history_model.hpp
  src/models/hand_history_model.cpp
  src/models/preflop_analyzer_model.hpp
  src/models/preflop_analyzer_model.cpp
  src/models/plo4_explorer_model.hpp
  src/models/plo4_explorer_model.cpp
  src/models/trainer_model.hpp
  src/models/trainer_model.cpp
  src/models/range_editor.hpp
  src/models/range_editor.cpp
  src/models/range_presets.hpp
  src/models/range_presets.cpp
  src/models/studio_controller.hpp
  src/models/studio_controller.cpp
)
target_include_directories(test_studio PRIVATE src)
target_link_libraries(test_studio PRIVATE Qt6::Core Qt6::Gui Qt6::Test SQLite::SQLite3 zstd solver_engine_prebuilt)
target_compile_options(test_studio PRIVATE -O3 -march=native -Wall -Wextra -Wpedantic)
add_test(NAME test_studio COMMAND test_studio)
