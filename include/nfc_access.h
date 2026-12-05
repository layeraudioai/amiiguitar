#pragma once
#ifdef __SWITCH__
void nfc_access_lock(void);
void nfc_access_unlock(void);
#else
static inline void nfc_access_lock(void){}
static inline void nfc_access_unlock(void){}
#endif
