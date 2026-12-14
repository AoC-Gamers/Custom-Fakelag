# Diagnóstico de gamedata

[custom_fakelag.games.txt](../../addons/sourcemod/gamedata/custom_fakelag.games.txt)
enlaza dos dependencias del motor en Linux x86 y Windows x86.

| Entrada | Sección | Función afectada |
| --- | --- | --- |
| `NET_LagPacket` | Signatures | Resolución de la función a la que se conecta el adaptador de paquetes. |
| `net_time` | Signatures y Addresses | Reloj del motor para programar la demora de paquetes. Windows deriva la dirección a partir de la firma. |

La consola y `sm exts list` identifican la entrada que impidió cargar la
extensión. Si ambas resuelven, el adaptador aplica su comprobación independiente
de identidad y ABI antes de permitir la activación de perfiles. Un selector
válido no acredita el perfil del motor.
[Identidades y pruebas del adaptador](sdk-runtime-references.md).

En SRCDS Linux x86 build `10097`, ambos símbolos están presentes. Se comprobó
el rechazo de carga cuando dejó de coincidir `NET_LagPacket` y cuando no se
pudo derivar `net_time`. Con gamedata original, la extensión cargó.
