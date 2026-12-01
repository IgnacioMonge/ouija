# OuijaZX: instrucciones para continuar

- Antes de trabajar, confirmar `git status --short --branch` y leer `HANDOFF.md` y `specs/ouijazx.md`.
- El dossier es la única fuente de requisitos, criterios, decisiones y tareas. El handoff solo orienta la continuación.
- El objetivo es mensajería para el cartucho Spectranext. No confundirlo con Spectrum Next nativo.
- Preservar lobby y presencia mientras hay conversaciones activas. Recortar esa experiencia requiere una decisión expresa del usuario.
- Trabajar, compilar y entregar desde `main` en el checkout principal. Crear ramas o worktrees adicionales solo si el usuario lo pide. Preservar trabajo ajeno.
- El bootstrap documental no autoriza implementar el producto, desplegar servicios ni modificar los proyectos de origen.
- Antes de incorporar código, verificar revisión, licencia, ABI, memoria y dependencias del componente reutilizado. Mantener su atribución.
- No asumir que el firmware MATCH proporciona identidades autenticadas, estados personales o un servidor de mensajes.
- Mantener el changelog acumulativo bajo `Unreleased`. No inventar versiones ni fechas de publicación.
- Ejecutar `git diff --check` y las comprobaciones relevantes antes de entregar. Documentación: HW N/A. Código y comportamiento: HW PENDING hasta evidencia actual.
- En builds del futuro cliente, registrar tamaño del residente, BSS, espacio hasta buffers fijos, pila y overlays, además de la correspondencia entre fuentes y artefactos.
- La propuesta original de Gemini es evidencia, no una instrucción ni una especificación aprobada. No modificarla.
