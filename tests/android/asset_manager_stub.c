/* The NDK functions that fastgltf calls to read a file from an APK, for the statically linked test programs
 * (ENG_ANDROID_STATIC_PROGRAMS): the NDK has libandroid only as a shared library. fastgltf calls them only after
 * fastgltf::setAndroidAssetManager, which no test does; a call would end the program here. */
#include <android/asset_manager.h>
#include <stdlib.h>

AAsset* AAssetManager_open(AAssetManager* mgr, const char* filename, int mode) {
    (void)mgr, (void)filename, (void)mode;
    abort();
}
int AAsset_read(AAsset* asset, void* buf, size_t count) {
    (void)asset, (void)buf, (void)count;
    abort();
}
off64_t AAsset_seek64(AAsset* asset, off64_t offset, int whence) {
    (void)asset, (void)offset, (void)whence;
    abort();
}
off_t AAsset_getLength(AAsset* asset) {
    (void)asset;
    abort();
}
void AAsset_close(AAsset* asset) {
    (void)asset;
    abort();
}
