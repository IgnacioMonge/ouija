# Handoff inicial de OuijaZX

Fecha: 2026-11-04. Destinatario: quien continúe el proyecto.

## Leer primero

El dossier canónico es [specs/ouijazx.md](specs/ouijazx.md). Contiene el alcance, la propuesta técnica, la evaluación de Gemini, los criterios de aceptación y las primeras tareas. Este archivo es el punto de entrada y no duplica esos contratos.

## Lo decidido por el usuario

- Crear una mensajería propia para el cartucho Spectranext, con lobby, usuarios y estados, al estilo de AOL/AIM.
- No reducir la experiencia a emparejar dos usuarios: el lobby y la presencia forman parte del producto.
- Nombre definitivo: **OuijaZX**.
- Crear un repositorio remoto y un directorio local en `C:\dev\OuijaZX`.
- Conservar las ideas de Gemini y las desarrolladas en esta conversación para continuar el trabajo.
- Explorar una mascota fantasmal estilizada; no se ha pedido ni aprobado una imagen concreta.

## Entregado en esta sesión

Concepto, primera especificación de trabajo, referencias fijadas a revisiones conocidas, evaluación de la propuesta original y siguiente hito. El original de Gemini se conserva íntegro en `docs/sources/gemini-original.txt`.

No se ha copiado código de SpecTalkZX ni Shatranj, no existe un servicio desplegado y no hay pruebas de producto realizadas. Los repositorios de origen se han consultado sin modificarlos.

La visibilidad inicial privada es una decisión operativa para conservar el material de trabajo sin publicarlo. No equivale a haber decidido la licencia del futuro código.

## Retomar

Empezar por **T-01** del dossier: cerrar las decisiones de identidad, presencia y transporte y presentar el contrato mínimo del primer hito. La recomendación de servicio central no es una implementación ya aprobada ni una prueba de compatibilidad.

El objetivo de la primera demostración incluye tres usuarios: dos conversan y el tercero puede verlos y escribirles. Mantener ese criterio evita convertir el producto en un chat de una sola pareja.

Autorización vigente: repositorio, directorio y handoff documental. Concepto aceptado; criterios técnicos detallados y primer cambio de código pendientes de aceptación. No desplegar infraestructura, contratar servicios, publicar una versión o modificar otros proyectos como efecto implícito de este handoff.

## Estado de comprobaciones

Solo documentación: HW N/A. El bootstrap comprueba los enlaces locales, la integridad del original y el diff antes de la publicación inicial. Los resultados de ejecución, memoria y hardware de OuijaZX permanecen sin verificar.
