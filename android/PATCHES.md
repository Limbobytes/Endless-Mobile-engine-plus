# SDL2 2.0.20 本地补丁说明(ES-Rework)

本仓库随附 `app/jni/src/SDL2-2.0.20.tar.gz`(官方发布包,sha256
`c56aba1d7b5b0e7e999e4a7698c70b63a3394ff9704b5f6e1c57e0c16f04dd06`)。
构建 Android APK 前,需要先解压并按需重打以下补丁——**补丁不随 tar.gz 分发,
解压后是干净的官方源码**。

## 准备步骤(所有平台必需)

```sh
cd android/app/jni/src
tar xzf SDL2-2.0.20.tar.gz          # 解出 SDL2-2.0.20 目录,符号链接 SDL2 即生效
# 把 SDL2 的 Java 层并入 gradle 工程(工程内 org/libsdl 是空目录):
cp -r SDL2-2.0.20/android-project/app/src/main/java/org/libsdl \
      ../../main/java/org/
```

`libjpeg-turbo`/`libpng`/`openal-soft`/`freetype`/`minizip`/`uuid` 已直接
随仓库分发,无需下载。也可改用上游脚本 `app/download_build_dependencies.sh`
联网重新下载(它会重新解压一个**未打补丁**的 SDL2,之后须按下文重打补丁)。

## 补丁清单

### 1. khronos 头文件优先级(仅 Termux 环境需要)

`SDL2-2.0.20/CMakeLists.txt`:把 `-idirafter .../src/video/khronos` 改为
`-I`。Termux 系统 `$PREFIX/include/EGL/eglplatform.h` 带 `__TERMUX__` 守卫,
会跳过 Android 分支使 `EGLNativeWindowType` 变成整数,导致 `SDL_egl.c`
编译报 "incompatible integer to pointer conversion";SDL 自带的 khronos
副本必须赢过系统头。**官方 NDK 不受影响,无需此补丁。**
注意:不能"另加一个 `-I`"绕过——clang 对同一目录同时出现 `-I` 与
`-idirafter` 有去重降级行为,会把该目录降到系统 include 之后。

### 2. ALooper_pollAll → pollOnce(仅 ndk-sysroot r30 / Termux 需要)

`SDL2-2.0.20/src/sensor/android/SDL_androidsensor.c`:`while` 循环中的
`ALooper_pollAll(...)` 改为 `ALooper_pollOnce(...)` 循环。Termux 的
ndk-sysroot r30 头文件把 `ALooper_pollAll` 无条件标记为
`__REMOVED_IN(1)`,编译报 "'ALooper_pollAll' is unavailable"。
官方 NDK(gradle 配置的 ndkVersion 26.3)编译目标 API 低于移除阈值,
**无需此补丁**。

### 3. iconv 探测移除(仅 Termux 环境需要)

`SDL2-2.0.20/CMakeLists.txt`:整体删除 iconv 探测(让 `HAVE_ICONV` 保持
未定义,走 SDL 内建实现)。Termux 环境下探针会命中
`$PREFIX/lib/libiconv.so`,而设备上不存在该库;且 Termux 的 iconv.h 把
`iconv_open` 改名为 `libiconv_open`,运行时无人提供。官方 NDK 的
sysroot 没有 libiconv,探针自然失败,**无需此补丁**。

### 4. IME 输入类型(所有平台必需——CJK 输入修复)

`SDL2-2.0.20/android-project/app/src/main/java/org/libsdl/app/SDLActivity.java`:
文本输入框的 `InputType` 由 `TYPE_TEXT_VARIATION_VISIBLE_PASSWORD` 改为
`TYPE_CLASS_TEXT | TYPE_TEXT_FLAG_NO_SUGGESTIONS`。可见密码变体会让多数
中文输入法拒绝或降级(无候选词/无组合窗口),游戏被锁死在拉丁输入;
普通文本 + 抑制联想则 IME 正常工作。

## 构建方法

按 `android/build_instructions.md`(上游文档):设置 `ANDROID_SDK_ROOT`
后,在 `android/` 目录执行 `gradlew assembleDebug`;产物在
`app/build/outputs/apk/debug/app-debug.apk`,可直接 `gradlew installDebug`
安装到连接的设备。C++ 侧由 gradle 的 `externalNativeBuild`(CMake,
ndkVersion 26.3.11579264,arm64-v8a + armeabi-v7a)驱动,入口
`app/jni/CMakeLists.txt`。
