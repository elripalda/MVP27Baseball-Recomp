# Building the Android app

You need what [BUILDING.md](../BUILDING.md) asks for, with `generated/` already made from your own disc, and:

| What | Version we used | Where it goes |
| --- | --- | --- |
| Android NDK | 30.0.16248370 | `android/ndk` |
| Android SDK: build tools and a platform | 35.0.1, android-35 | `android/sdk` (`build-tools/35.0.1`, `platforms/android-35`) |
| SDL2, the source code | 2.32.10 | `android/SDL2` |
| A JDK | 21 | on your `PATH` (`javac`, `java`, `keytool`) |
| The Windows release of the same version | | anywhere |

**First put the patch in.** The Android app of version 0.5 was built with [`android-0.5.patch`](android-0.5.patch), which isn't part of `runtime` yet. It changes 18 files in `runtime` and adds `android.cpp` and `frontend_touch.inc`. Without it there is no Android app. From the folder above this one:

```
git apply android/android-0.5.patch
```

The versions for Windows, Mac and Linux were built without it. Use a copy of the source of its own for Android.

Then, from the same folder:

```
python android/build_android.py native 8
python android/build_android.py pack MVP27-College-Baseball-v0.5-Windows-x64.zip
python android/build_android.py apk
```

The app is `android/out/MVP27-Android.apk`, for 64-bit ARM and Android 10 or newer. We built it on Windows. The script looks for the right tools on Linux and on a Mac too, but nobody has tried that.

- **`pack`** takes the mod, textures, menus and sounds out of the Windows release. They are not in this repository. It stops when something is in there that must not be in an app, such as a disc image, a song or a save.
- **`apk`** signs with a test key, `android/test.keystore`, which it makes the first time. An app with another key does not install over it.
- **`apk release 0.5`** makes an unsigned app in `android/release`. Sign it with your own key: `apksigner sign --ks YOUR.keystore APP.apk`.

## What is what

- `app/java/com/mvp27/baseball/SetupActivity.java`: the first page. It unpacks the game once for each version and puts the log of the last starts into Downloads.
- `app/java/com/mvp27/baseball/MvpActivity.java`: the game itself, on top of SDL's activity, and the file chooser.
- `app/java/com/recomplauncher/savedoor/RecompSaveDoor.java`: from [RecompLauncher](https://github.com/elripalda/RecompLauncher), unchanged. It lets that launcher, and nobody else, back up the saves.
- `../runtime/src/android.cpp` and `frontend_touch.inc`, once the patch is in: the way into the program, and the buttons on the screen. Everything else for Android is in the shared files, most of it behind `__ANDROID__`.

The setup page has a plain background and a plain logo here, so the one in the released app looks a little different.
