# Nexus Bacán

Código fuente de **Nexus Bacán**, la versión de OH! QUÉ BACÁN de Nexus: juegos de Nintendo Switch instalados en un disco USB, con Atmosphère.

Se distribuye en [OQB-HATS-PACK](https://github.com/ohquebacan/OQB-HATS-PACK/releases/tag/nexus-1.0) (`OQB-NEXUS-BACAN-2.zip`) y se instala desde OQB Updater.

## Ramas

| Rama | Qué es | Licencia |
|---|---|---|
| [`atmosphere`](../../tree/atmosphere) | Atmosphère 1.12.2 con el soporte USB de Nexus y nuestros cambios (package3, `nexus-loader.kip`) | GPL-2.0 |
| [`manager`](../../tree/manager) | Nexus Manager Bacán (la app de la Switch), basado en Sphaira | GPL-3.0 |

Versión 1.4.1: `atmosphere` @ `38b087f2b`, `manager` @ `daee50a`.

El overlay de estado del USB se distribuye tal como lo publica Nexus; su autor no publicó el código.

## Compilar

- **atmosphere**: igual que Atmosphère oficial (devkitPro con libnx). El package3 sale de `make`; `nexus-loader.kip` va en `atmosphere/kips/` y se carga con una línea `kip1=` en hekate_ipl.ini.
- **manager**: devkitPro con CMake; los pasos están en [BUILDING.md](../../blob/manager/BUILDING.md).

## Créditos

- [Atmosphère](https://github.com/Atmosphere-NX/Atmosphere): SciresM y el equipo de Atmosphère.
- [Nexus](https://github.com/TR4UNEXUS): TR4UNEXUS (Nexus-Atmosphere, Nexus-USB-Firmware, Nexus-Manager-Source).
- [Sphaira](https://github.com/ITotalJustice/sphaira): ITotalJustice.
- borntohonk, CostelaCNX (Atmosphere-CNX) y [Horizon-OC](https://github.com/Horizon-OC) por piezas puntuales.
