// The CC310 library finds a curve's numbers in a table that names all eleven it
// knows, so the linker keeps 7 KB of curves nobody asks for. Bluetooth pairing
// (Bluefruit's ECDH) is the only user, with P-256; taking the lookup's place
// leaves the other ten out. The other function of its object file, a curve built
// from given numbers, has no user: with one, the linker would say "multiple
// definition" here.
#if defined(NRF52_PLATFORM) && defined(USE_CC310_HW_CRYPTO)
#include <Adafruit_nRFCrypto.h>
#include "nrf_cc310/include/crys_ecpki_domain.h"

extern "C" const CRYS_ECPKI_Domain_t* SaSi_ECPKI_GetSecp256r1DomainP(void);

extern "C" const CRYS_ECPKI_Domain_t* CRYS_ECPKI_GetEcDomain(CRYS_ECPKI_DomainID_t id) {
  return id == CRYS_ECPKI_DomainID_secp256r1 ? SaSi_ECPKI_GetSecp256r1DomainP() : nullptr;
}
#endif
