# Reuse the same asset readers, skin weights and animation sampler as AssimpExporter.
find_package(assimp CONFIG REQUIRED)
set(exporter "${CMAKE_CURRENT_SOURCE_DIR}/../../CoreRuntime/UtilityLibs/AssimpExporter")
add_executable(NifBlenderReader reader.cpp effects.cpp topology.cpp
    "${exporter}/AssetLoader.cpp" "${exporter}/AnimationExporter.cpp"
    "${exporter}/MeshExtractor.cpp" "${exporter}/SkinBindPose.cpp"
    "${exporter}/FbxWriter.cpp" "${exporter}/TextureExporter.cpp")
target_include_directories(NifBlenderReader PRIVATE "${exporter}")
target_link_libraries(NifBlenderReader PRIVATE NiAnimation NiMesh NiCollision NiParticle
    NiPortal assimp::assimp windowscodecs ole32)
target_compile_features(NifBlenderReader PRIVATE cxx_std_20)
