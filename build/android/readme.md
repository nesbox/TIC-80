# USEFUL ADB COMMANDS

## VERSION
`version.properties` is the release F-Droid reads (#3082); keep it equal to the
tag — `bin/release/check-android-version.sh` checks it in the release workflow.
In fdroiddata: `UpdateCheckData: build/android/version.properties|versionCode=(\d+)|.|versionName=(\S+)`.

## BUILD IN DOCKER

You may need to add exec `sdkmanager "ndk;30.0.16248370"` just before `./gradlew assembleRelease`, the version must match the one shown in `app/build.gradle`.

```
winpty docker exec -it nice_goldwasser bash -c "cd /tic80/build/android && ./gradlew assembleRelease" && adb install -r app/build/outputs/apk/arm8/release/app-arm8-release.apk && adb shell am start -n com.nesbox.tic/com.nesbox.tic.TIC
```

## INSTALL APP AND RUN
```
release: adb install -r app/build/outputs/apk/arm8/release/app-arm8-release.apk && adb shell am start -n com.nesbox.tic/com.nesbox.tic.TIC

debug: adb install -r app/build/outputs/apk/arm8/debug/app-arm8-debug.apk && adb shell am start -n com.nesbox.tic/com.nesbox.tic.TIC
```

## VIEW APP LOG
```
adb logcat --pid `adb shell pidof com.nesbox.tic`
```

## STOP APP
```
adb shell am force-stop com.nesbox.tic
```
