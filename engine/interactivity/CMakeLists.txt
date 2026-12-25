# engine_interactivity: KHR_interactivity behaviour graphs (plan F16): JSON -> validated Graph, value evaluation.
# CPU only: no RHI, no renderer. C++23 (std::expected).
add_library(engine_interactivity STATIC
    Value.h
    Operations.h
    Operations.cpp
    Pointer.h
    Pointer.cpp
    Graph.h
    Graph.cpp
    MathOps.cpp
    Evaluator.h
    Evaluator.cpp
    Hover.h
    Hover.cpp
    Runtime.h
    Runtime.cpp
    AnimationControl.h
    AnimationControl.cpp
    ObjectModel.h
    ObjectModel.cpp
    Session.h
    Session.cpp
    Cvars.h
    Cvars.cpp)
add_library(engine::interactivity ALIAS engine_interactivity)
target_compile_features(engine_interactivity PUBLIC cxx_std_23)
target_include_directories(engine_interactivity PUBLIC "${PROJECT_SOURCE_DIR}/engine")
target_link_libraries(engine_interactivity
    PUBLIC engine::engine engine::scene engine::asset
    PRIVATE nlohmann_json::nlohmann_json)
if(MSVC)
    target_compile_options(engine_interactivity PRIVATE /W4 /WX /permissive- /utf-8 /external:W0)
else()
    target_compile_options(engine_interactivity PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
