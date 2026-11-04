# OuijaZX

Mensajería propia para el cartucho **Spectranext**, inspirada en la experiencia de AOL/AIM: entrar, ver quién está conectado y conversar desde el Spectrum.

**Estado:** concepto y handoff inicial. Todavía no hay cliente, servidor ni binarios de OuijaZX.

## La experiencia

- Lobby como pantalla principal, con usuarios y estados.
- Identidad persistente y contactos favoritos.
- Estados disponible, ausente y ocupado.
- Conversaciones privadas, avisos de mensajes y un historial reciente acotado.
- Seguir visible y poder recibir mensajes de otros contactos mientras se conversa.

El nombre elegido por el usuario es **OuijaZX**. La dirección visual conserva la relación con Spectranext y contempla un fantasma estilizado; todavía no existe un logo aprobado.

## Continuar el trabajo

1. Leer [HANDOFF.md](HANDOFF.md).
2. Usar [specs/ouijazx.md](specs/ouijazx.md) como única fuente de requisitos, decisiones, evidencias y siguientes tareas.
3. Consultar la [propuesta original de Gemini](docs/sources/gemini-original.txt) junto a su evaluación en el dossier.

La base propuesta reutiliza componentes de SpecTalkZX y las lecciones del lobby MATCH de NetChessZX/Shatranj. Un servicio propio de presencia y distribución de mensajes es la dirección recomendada, todavía pendiente de comprobar su contrato y transporte.

El proyecto está destinado inicialmente al **cartucho Spectranext**; Spectrum Next nativo es una plataforma distinta.

## Desarrollo

No hay instrucciones de compilación propias todavía. No usar los tamaños o pruebas de los proyectos de origen como resultados de OuijaZX. La creación de este repositorio autoriza su preparación documental; la implementación del producto es el siguiente encargo.
