# Estudios históricos de interfaz

Estas demos permiten probar la interfaz en un Spectrum 48K sin cartucho ni red. Para reconstruirlas y ejecutar las pruebas de CPU se necesitan el historial Git local, z88dk en `PATH`, Python 3.11, Pillow y el módulo `z80`.

```powershell
& 'C:/Program Files/Python311/python.exe' tools/build_contacts_demo.py
& 'C:/Program Files/Python311/python.exe' tools/test_contacts_demo.py
& 'C:/Program Files/Python311/python.exe' tools/build_config_demo.py
& 'C:/Program Files/Python311/python.exe' tools/test_config_demo.py
& 'C:/Program Files/Python311/python.exe' tools/build_mockup.py
& 'C:/Program Files/Python311/python.exe' tools/test_mockup.py
```

`contacts-demo.c` y `config-demo.c` conservan la interfaz anterior a los overlays. Los scripts de compilación recuperan fuentes, recursos, generador y referencias visuales de `b7a236db38e23bdb403f35c2607cb1d6d9aa51e9`, el commit que incorporó CONFIG. Las salidas son `build/contacts-demo/Contactos16.tap` y `build/config-demo/ConfigMockup.tap`. Cada directorio contiene un `build.json` con la revisión y los hashes de entrada. Las pruebas arrancan el TAP, accionan la matriz de teclado y verifican pantalla, navegación y pila.

La maqueta de pantalla dividida conserva dos versiones reproducibles.

- La referencia T-25, `specs/mockups/OuijaZX-Mockup.tap`, corresponde a `2fbd9cba8a1d0641e119acdb4f1e00f5eda76645`. Ocupa 16.169 B y su SHA-256 es `a43e1cb489ae488c3619cf9a09a199a6eb9a26d035844c4c0cbb013b5d31de01`. La compilación genera `build/mockup/golden/OuijaZX-Mockup.tap` y exige igualdad byte a byte con la referencia versionada. La prueba ejecuta la suite Z80 original.
- La revisión posterior, `build/mockup/OuijaZX-Mockup.tap`, usa el `split-view.c` del árbol actual con el renderer de `fd08676125ad177253934f84b5acd5e465815bcd`, anterior a v40. Ocupa 16.054 B con el compilador comprobado y se valida con la suite actual. Cada variante guarda sus propios `mockup-build.json` y `mockup-tests.json`.

Las fuentes recuperadas conservan sus atribuciones bajo `historical` en cada directorio de salida. Las pruebas se ejecutan en CPU emulada. Queda pendiente el cartucho físico.
