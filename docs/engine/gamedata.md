# Diagnóstico de gamedata

[custom_fakelag.games.txt](../../addons/sourcemod/gamedata/custom_fakelag.games.txt)
enlaza dos dependencias del motor en Linux x86 y Windows x86.

| Entrada | Sección | Función afectada |
| --- | --- | --- |
| `NET_LagPacket` | Signatures | Resolución de la función a la que se conecta el adaptador de paquetes. |
| `net_time` | Signatures y Addresses | Reloj del motor para programar la demora de paquetes. Windows deriva la dirección a partir de la firma. |

La consola y `sm exts list` identifican la entrada que impidió cargar la
extensión. Si ambas resuelven, el adaptador aplica su comprobación independiente
del [contrato de paquetes](sdk-runtime-references.md). Busca el resultado en
el log de SourceMod.

- `Packet adapter accepted` indica que el motor superó la comprobación.
  La política LAN sigue siendo independiente.
- `Packet adapter refused` indica la etapa incompatible. En modo bajo demanda,
  la extensión puede quedar cargada y rechazar la activación de los perfiles.
  Si se exige el hook permanente y la política LAN permite usarlo, su fallo
  impide completar la carga.

En SRCDS Linux x86 build `10097`, ambos símbolos están presentes. Se comprobó
el rechazo de carga cuando dejó de coincidir `NET_LagPacket` y cuando no se
pudo derivar `net_time`. Con gamedata original, la extensión cargó.
