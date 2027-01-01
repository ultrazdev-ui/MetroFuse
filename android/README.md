# MetroFuse para Android

Esqueleto Gradle + NDK para compilar MetroFuse (ROM USA `AMTE` y EUR `AMTP`) en Android (`arm64-v8a`, API 26+).

## Requisitos
- Android Studio (o Gradle 8.7+) con **JDK 17+**
- Android SDK **35** y **NDK 28.2.13676358**
- Las clases Java de `org.libsdl.app` de **SDL3** (`release-3.2.26`), copiadas en:
  `android/app/src/main/java/org/libsdl/app/`

## Estado actual (MVP)
- Compila el núcleo nativo (`libmain.so`) + `libSDL3.so` con soporte USA/EUR, menús en español, Redux, widescreen y vibración.
- Usa mandos físicos Bluetooth/USB (`SDL_Gamepad`).
- RetroAchievements y el auto-updater están desactivados temporalmente en Android (`__ANDROID__`).
- Pendiente para uso diario sin mando: añadir overlay táctil en pantalla y selector de ROM con Storage Access Framework (SAF).

## Cómo compilar
- Las clases Java de SDL3 (`org.libsdl.app`) ya están copiadas en `android/app/src/main/java/org/libsdl/app/`.
- Abre la carpeta `android/` en Android Studio o ejecuta `gradle assembleDebug`.
