# Referencias SDK y runtime

## Validación al cargar

Linux y Windows x86 habilitan los perfiles cuando el motor cumple las
comprobaciones de la ABI de paquetes. Los identificadores y hashes de las
muestras sirven para reproducir las pruebas. No se usan para autorizar el motor.

- **Linux.** Se resuelven con SourceMod ocho símbolos de `engine_srv.so`,
  incluidos los símbolos locales. Se contrastan las direcciones de gamedata,
  los segmentos de código y datos, los campos del paquete, las llamadas de
  recepción y la reconstrucción del lector. El adaptador obtiene la tabla
  directamente de `_ZL11net_packets`.
- **Windows.** Se verifica la estructura PE32 de `engine.dll` y se aplican las
  reubicaciones en una copia. Las funciones de paquetes se localizan por sus
  instrucciones y llamadas. Dos referencias deben coincidir para el reloj y
  para la tabla del vector. Se comparan cabeceras, permisos y código cargado
  con la imagen reubicada, con la excepción acotada de
  [FillServerInfo](windows-load-order.md).
- **Ambos.** El reloj debe ser finito. Se comprueban la disposición del SDK,
  la capacidad de recepción, los caminos de datos nuevos y en cola y la llamada
  al lector. El adaptador solo trabaja con entradas de la tabla nativa.

Las comprobaciones de instrucciones son conservadoras. Una recompilación puede
cambiar el código generado y exigir revisar las secuencias aunque la interfaz
externa sea idéntica. Las comprobaciones cubren los puntos indicados, sin
garantizar toda la semántica del motor. Ante un rechazo, revisar
[las firmas y el diagnóstico](gamedata.md) y repetir las pruebas en servidor.

## Referencias históricas de Linux

Los builds Linux `23990100` y `26770943` comparten versión de juego `2.2.4.3`.
Para `26770943`, la comparación de las rutinas de recepción y de sus datos
referenciados conservó el layout, la asignación del buffer y la reconstrucción
del lector. El adaptador usa un RVA distinto para `NET_LagPacket`. El puntero a
la tabla y el reloj conservan sus RVAs.

Para probar el contrato actual sobre un archivo, consulta la
[guía de validación](../testing/README.md).

### Evidencia del build 23990100

- Juego: L4D2 `2.2.4.3`, Steam build `23990100`; exe build `10097`,
  `Jun 30 2026 18:39:58`.
- Módulo: ELF32 i386 `engine_srv.so`.
- SHA-256: `8f8093a18bba14cb73fc11589687bfb8156b00328b7413d697f1a76ed4b7621a`.
- GNU build ID: `b152439170af081a0d31fc357364a4cd4caa56ac`.
- Procedencia: módulo del servidor dedicado identificado.
- Manifiesto con símbolos, offsets y capacidad (evidencia histórica).

Un destino ajeno a la tabla tiene capacidad cero y se delega al motor original.

## Contrato observado en el binario

Desensamblado directamente del módulo identificado, no inferido de netprops:

| Función/símbolo | RVA |
|---|---:|
| `NET_LagPacket(bool, netpacket_s*)` | `0x1b36b0` |
| `NET_GetPacket(int, unsigned char*)` | `0x1b7350` |
| `NET_ProcessSocket(int, IConnectionlessPacketHandler*)` | `0x1b7470` |
| `NET_ReceiveDatagram(int, netpacket_s*)` | `0x1b6870` |
| `NET_GetLoopPacket(netpacket_s*)` | `0x1b3a40` |
| `CBitRead::StartReading(void const*, int, int, int)` | `0x2476e0` |
| `net_time` (`double`) | `0x39c140` |
| `_ZL11net_packets` (puntero a tabla) | `0x39c4d0` |

Convención de llamada: función libre cdecl i386, argumentos bool/puntero en pila.
El stride nativo de paquete es 80 bytes, alineación 4. Campos observados:
`from=0`, `source=12`, `received=16`, `data=24`, `message=28`, `size=64`,
`wiresize=68`, `stream=72`, `pNext=76`. `netadr_t` ocupa 12 bytes y el lector 36.
Los checks de tamaño/alineación son static_asserts Linux x86; se comprueban los
campos usando direcciones de un objeto SDK real, sin packing ni `offsetof` sobre
un tipo no standard-layout.

`NET_ProcessSocket` asigna `0x37ab8` bytes: cabecera de freelist de 8 y buffer
`0x37ab0`. Pasa `bloque+8` a `NET_GetPacket`, que lo coloca en `packet.data`.
Es el caller directo observado de `NET_GetPacket`. `NET_ReceiveDatagram` utiliza
esa misma capacidad en recepción. La capacidad no se deduce de `size` ni de la
longitud del lector. Los límites internos de la cola siguen siendo independientes.

En `NET_GetPacket`, tanto las rutas de datos nuevos como la ruta
`NET_LagPacket(false, packet)` convergen en `0x1b7400`. En `0x1b7424` el caller
invoca `CBitRead::StartReading(data, size, 0, -1)` antes de devolver un paquete
válido. El lector en el punto del hook puede ser viejo o no estar preparado;
por ello **no se captura ni se restaura su memoria**. Se conserva payload y
metadatos escalares; el caller reconstruye todos los punteros del lector a partir
del buffer vivo. Esto también vale cuando `newdata=false`, con `size` inicialmente
cero pero una asignación completa disponible.

La restauración nativa de `NET_LagPacket` escribe `net_time` actual en `received`.
El adaptador reproduce esa semántica ahora verificada. La hora original queda
en el paquete propietario y `releaseAt` sigue siendo independiente.

## SDK y límites de plataforma

SDK usado: AlliedModders HL2SDK rama `l4d2`, revisión
`2a31cd007b2d7d2f964dc093eedcf7a812cf9dd6`:

- [Paquete](https://github.com/alliedmodders/hl2sdk/blob/2a31cd007b2d7d2f964dc093eedcf7a812cf9dd6/public/inetchannel.h).
- [Lector](https://github.com/alliedmodders/hl2sdk/blob/2a31cd007b2d7d2f964dc093eedcf7a812cf9dd6/public/tier1/bitbuf.h).
- [Dirección](https://github.com/alliedmodders/hl2sdk/blob/2a31cd007b2d7d2f964dc093eedcf7a812cf9dd6/public/tier1/netadr.h).

En esta revisión `bf_read` deriva de `CBitRead`. La documentación antigua que
separaba `old_bf_read` en Linux y `CBitRead` en Windows no corresponde a este SDK.
Los punteros internos se reconstruyen mediante el caller comprobado, no copiando
un lector ni cambiando un único supuesto `m_pData`.

El [catálogo ELF de L4D2node](https://binaries.l4d2node.org/) fue una referencia
inicial, pero tiene direcciones distintas y no sustituye al binario local
identificado. Sus tipos de Ghidra no son autoridad automática. Las netprops son
SendTables y no describen el layout de paquetes.

## Referencia histórica de Windows

Los archivos `engine.dll` del cliente y del servidor dedicado analizados en la
prueba original compartían el SHA-256
`8a6d468059394bf4cfce32f11dcba12ef45de88da1373084d5a2916d0bf7ba86`.
Procedencia dedicada: app 222860, depot 222862, manifest 3949057889917418048,
build 23990100, versión 2.2.4.3/build 10097. Se comprobó el módulo realmente cargado,
sus direcciones y la extensión instalada; 32 casos UDP y 17 API con cliente real.
Consulta la [validación histórica y sus límites](../testing/windows-engine-validation.md).
La investigación posterior reprodujo el fallo tras mapa/desconexión con LAN 1
también en vanilla; LAN 0 cerró correctamente en los ensayos comparativos. Los
antiguos c0000409 siguen sin atribución completa; véase [validación](../testing/validation.md). Para repetir la validación de la convivencia con Left4DHooks, consulta
[orden de carga](windows-load-order.md).

Matriz vigente y evidencia por revisión: [validation.md](../testing/validation.md).
