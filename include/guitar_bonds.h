#pragma once
#include "classic/btstack_link_key_db.h"
// Keep temporary Wii sessions out of the receiver's persistent bond store.
const btstack_link_key_db_t *guitar_bonds(const btstack_link_key_db_t *storage);
