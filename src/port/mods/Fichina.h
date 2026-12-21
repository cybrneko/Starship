#pragma once

#include <stdbool.h>
#include <stdint.h>

#define CVAR_RENAME_FORTUNA "gRenameFortunaToFichina"

#ifdef __cplusplus
extern "C" {
#endif

// These helpers only select the text or texture to draw. The original
// planet and level identities remain the caller's responsibility.
char* Fichina_Abbreviation(char* original, bool isFortuna);
uint8_t* Fichina_TitleCard(uint8_t* original, bool isFortuna);

#ifdef __cplusplus
}
#endif
