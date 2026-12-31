#pragma once
#include "trust.h"
#include <mbedtls/ecdsa.h>
#include <mbedtls/sha256.h>

namespace remote {
// P-256, uncompressed SEC1 public key and compact r || s signature.
// Called by HTTP only. The control task performs no signing or verification.
inline bool verifyDevice(const PublicKey &pub,const char *message,const uint8_t *sig) {
  mbedtls_ecp_group group;
  mbedtls_ecp_point point;
  mbedtls_mpi r,s;
  mbedtls_ecp_group_init(&group);
  mbedtls_ecp_point_init(&point);
  mbedtls_mpi_init(&r);
  mbedtls_mpi_init(&s);
  uint8_t hash[32];
  bool ok=mbedtls_ecp_group_load(&group,MBEDTLS_ECP_DP_SECP256R1)==0 &&
    mbedtls_ecp_point_read_binary(&group,&point,pub.data,sizeof(pub.data))==0 &&
    mbedtls_ecp_check_pubkey(&group,&point)==0;
  if(ok && sig) ok=mbedtls_sha256((const unsigned char*)message,strlen(message),hash,0)==0 &&
    mbedtls_mpi_read_binary(&r,sig,32)==0 && mbedtls_mpi_read_binary(&s,sig+32,32)==0 &&
    mbedtls_ecdsa_verify(&group,hash,sizeof(hash),&point,&r,&s)==0;
  mbedtls_mpi_free(&r);
  mbedtls_mpi_free(&s);
  mbedtls_ecp_point_free(&point);
  mbedtls_ecp_group_free(&group);
  return ok;
}
}
