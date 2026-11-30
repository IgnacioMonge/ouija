; The renderer fixture's AppView behind view.h's const alias, as resident_ports.asm binds app.c.
SECTION code_user
EXTERN _fixture_view
PUBLIC _view_facts
defc _view_facts = _fixture_view
