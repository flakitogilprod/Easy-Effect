# EASY EFFECT 0.1 (Flakito Gil Prod)
## Obtener el VST3 y el instalador
A) GitHub: crea un repositorio, sube TODO el contenido (incluida la carpeta .github), abre Actions > Windows VST3 > Run workflow y descarga EasyEffect-Windows.
B) En tu PC: instala Visual Studio 2022 (C++), CMake y Git; luego:
    cmake -B build -A x64
    cmake --build build --config Release
## Instalar y cargar en FL Studio
Ejecuta EasyEffect-Setup.exe (o copia "EASY EFFECT.vst3" a C:\Program Files\Common Files\VST3).
FL Studio: Options > Manage plugins > Find installed plugins. Añádelo en un slot del Mixer de la pista de voz.
## Uso
Reproduce en FL para capturar la onda. Elige un efecto y arrastra sobre la onda; clic derecho borra la zona.
Vuelve a reproducir para oírlo. EN VIVO aplica el efecto a toda la señal. El audio original no se modifica.
## Limitaciones de esta versión
- Sin curvas de intensidad dibujadas, renombrar preset (renombra el archivo), menú, AUTO, botón Play ni modo compacto.
- REVERSE invierte el segmento anterior (en tiempo real no se conoce el futuro).
- DEMON cambia el tono; no controla formantes por separado y puede sonar granulado.
- Las zonas usan segundos: si cambias el tempo, hay que ajustarlas. La onda capturada no se guarda.
- La cadena de efectos tiene orden fijo. Fade In/Out son globales.
## Pruebas pendientes (no realizadas)
Compilar, cada efecto, sincronía, automatización, presets, guardado del proyecto y CPU.
