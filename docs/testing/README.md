# Validación

La compilación SourcePawn, las regresiones C++ y las herramientas Python se
comprueban por Make. Las pruebas Windows requieren Windows y MSVC x86.
Los fixtures de identidad del motor conservan sus bytes originales.

Las pruebas aisladas usan transporte simulado: no acreditan efectos de red reales,
cliente humano, disponibilidad de BuiltinVotes ni compatibilidad con otro engine.
Históricamente se comprobaron en Windows carga y recarga con Left4DHooks activo.
La investigación de cierre reprodujo el fallo también en vanilla con sv_lan 1;
los antiguos errores 0xc0000409 siguen sin atribución completa.
## Compatibilidad de paquetes

Desde Linux se pueden comprobar los módulos sin ejecutarlos. Ambos targets
usan el código de validación del producto y requieren un compilador C++14.

```sh
make test-linux-engine ENGINE_MODULE=/ruta/al/engine_srv.so
make test-windows-engine ENGINE_MODULE=/ruta/al/engine.dll
```

- En Linux se probaron los ELF de referencia 23990100 y 26770943 y una copia
  del segundo con otro GNU build ID. En cada caso se rechazaron diez cambios
  en los argumentos, campos, capacidad, llamadas y lector.
- En SRCDS Linux x86 aislado, el motor 26770943 y la copia con otro ID
  permitieron activar el hook, cambiar de mapa y desactivarlo. Una firma
  que resolvía a otra función impidió la activación. Restaurar el gamedata
  recuperó el funcionamiento. Sin clientes humanos.
- En Windows se analizó el archivo PE32 del cliente con SHA-256
  `d451800729322f25bfc65d58a408edb4f4243a8ea8c26fabccbba4bc7ecc1db3`.
  Se probaron dos bases, un cambio de marca de tiempo, diez cambios del
  contrato por base y cabeceras inválidas. El validador Win32 se compiló
  de forma cruzada. Quedan pendientes MSVC x86 y SRCDS Windows.
- `tests/python/verify_windows_engine.py` reproduce exclusivamente la
  referencia histórica por hash y direcciones. Para comprobar compatibilidad
  en otras compilaciones usa `make test-windows-engine`.


Los resultados nuevos van a .build o a los artefactos de CI; los informes completos
se conservan fuera del repositorio público.

El ensayo aislado histórico de informes completó 177 comprobaciones por idioma,
44 regresiones y cinco ejecuciones de muestreo. Utilizó SourceMod real con clientes
y transporte simulados; no acredita partidas humanas ni BuiltinVotes real.
