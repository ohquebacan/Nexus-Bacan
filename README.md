# Nexus Bacán

Código fuente de **Nexus Bacán**, la versión de OH! QUÉ BACÁN de Nexus: juegos de Nintendo Switch instalados en un disco USB, con Atmosphère.

Se distribuye en [OQB-HATS-PACK](https://github.com/ohquebacan/OQB-HATS-PACK/releases/tag/nexus-1.0) (`OQB-NEXUS-BACAN-2.zip`) y se instala desde OQB Updater.

## Ramas

| Rama | Qué es | Licencia |
|---|---|---|
| [`atmosphere`](../../tree/atmosphere) | Atmosphère con el soporte USB de Nexus (base NX2) y nuestros cambios (package3, `stratosphere.romfs`, `nexus-loader.kip`) | GPL-2.0 |
| [`atmosphere-oc`](../../tree/atmosphere-oc) | La misma base con overclock, Horizon-OC 2.7.0 (`nexus-oc/`: `hoc.kip` y `exosphere.bin`) | GPL-2.0 |
| [`manager`](../../tree/manager) | Nexus Manager Bacán (la app de la Switch), basado en Sphaira | GPL-3.0 |
| [`overlay`](../../tree/overlay) | Overlay «Nexus Bacán» para Ultrahand/Tesla: estado del USB y expulsar con seguridad, hecho con libtesla | GPL-2.0 |

Versión 1.5.0: `atmosphere` @ `15ad151e1`, `manager` @ `97611e887`, `overlay` @ `fdcaaa58d`.

## Compilar

- **atmosphere**: igual que Atmosphère oficial (devkitPro con libnx). El package3 sale de `make`; `nexus-loader.kip` va en `atmosphere/kips/` y se carga con una línea `kip1=` en hekate_ipl.ini.
- **manager**: devkitPro con CMake; los pasos están en [BUILDING.md](../../blob/manager/BUILDING.md).
- **overlay**: devkitPro con libnx; `make` en la carpeta (el nombre del .ovl sale del nombre de la carpeta).

## Créditos

- [Atmosphère](https://github.com/Atmosphere-NX/Atmosphere): SciresM y el equipo de Atmosphère.
- [Nexus](https://github.com/TR4UNEXUS): TR4UNEXUS (Nexus-Atmosphere, Nexus-USB-Firmware, Nexus-Manager-Source).
- [Sphaira](https://github.com/ITotalJustice/sphaira): ITotalJustice.
- [libtesla](https://github.com/WerWolv/libtesla): WerWolv.
- borntohonk, CostelaCNX (Atmosphere-CNX) y [Horizon-OC](https://github.com/Horizon-OC) por piezas puntuales.
