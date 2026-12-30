#!/usr/bin/env bash
# Coustom OS — Release checksum & dual classical + post-quantum signer.
# Produces:
#   SHA256SUMS             (fast integrity verification)
#   SHA256SUMS.ed25519.sig (Ed25519 classical signature)
#   SHA256SUMS.mldsa65.sig (ML-DSA-65 NIST post-quantum signature; requires OpenSSL 3.5+)
#
# Usage:
#   ./sign_iso.sh --keygen [KEY_DIR]
#   ./sign_iso.sh --sign   ISO_PATH [KEY_DIR]
#   ./sign_iso.sh --verify ISO_PATH [KEY_DIR]

set -euo pipefail

DEFAULT_KEY_DIR="${HOME}/.config/coustom-os/release-keys"

die() { echo "ERROR: $*" >&2; exit 1; }
command -v openssl >/dev/null 2>&1 || die "openssl is required."
command -v sha256sum >/dev/null 2>&1 || die "sha256sum is required."

has_mldsa65() {
    openssl list -signature-algorithms 2>/dev/null | grep -qi 'ML-DSA-65'
}

mode="${1:-}"
case "${mode}" in
    --keygen)
        key_dir="${2:-$DEFAULT_KEY_DIR}"
        umask 077
        mkdir -p "${key_dir}"
        ed_priv="${key_dir}/coustom-ed25519.pem"
        ed_pub="${key_dir}/coustom-ed25519.pub.pem"
        [[ ! -e $ed_priv ]] || die "Refusing to overwrite existing key: ${ed_priv}"
        openssl genpkey -algorithm ED25519 -out "${ed_priv}"
        openssl pkey -in "${ed_priv}" -pubout -out "${ed_pub}"
        chmod 0644 "${ed_pub}"
        echo "Created Ed25519 keypair in ${key_dir}"

        if has_mldsa65; then
            pq_priv="${key_dir}/coustom-mldsa65.pem"
            pq_pub="${key_dir}/coustom-mldsa65.pub.pem"
            [[ ! -e $pq_priv ]] || die "Refusing to overwrite existing key: ${pq_priv}"
            openssl genpkey -algorithm ML-DSA-65 -out "${pq_priv}"
            openssl pkey -in "${pq_priv}" -pubout -out "${pq_pub}"
            chmod 0644 "${pq_pub}"
            echo "Created ML-DSA-65 keypair in ${key_dir}"
        else
            echo "WARN: openssl lacks ML-DSA-65 (needs OpenSSL 3.5+); generated Ed25519 only." >&2
        fi
        ;;
    --sign)
        iso="${2:-}"
        key_dir="${3:-$DEFAULT_KEY_DIR}"
        [[ -f $iso ]] || die "ISO not found: ${iso}"
        iso_dir="$(cd "$(dirname "${iso}")" && pwd)"
        iso_name="$(basename "${iso}")"
        ed_priv="${key_dir}/coustom-ed25519.pem"
        pq_priv="${key_dir}/coustom-mldsa65.pem"
        [[ -f $ed_priv ]] || die "Missing ${ed_priv}; run --keygen first."

        (cd "${iso_dir}" && sha256sum "${iso_name}" > SHA256SUMS)
        openssl pkeyutl -sign -inkey "${ed_priv}" -rawin \
            -in "${iso_dir}/SHA256SUMS" -out "${iso_dir}/SHA256SUMS.ed25519.sig"
        echo "Signed SHA256SUMS with Ed25519 -> ${iso_dir}/SHA256SUMS.ed25519.sig"

        if [[ -f $pq_priv ]] && has_mldsa65; then
            openssl pkeyutl -sign -inkey "${pq_priv}" -rawin \
                -in "${iso_dir}/SHA256SUMS" -out "${iso_dir}/SHA256SUMS.mldsa65.sig"
            echo "Signed SHA256SUMS with ML-DSA-65 -> ${iso_dir}/SHA256SUMS.mldsa65.sig"
        fi
        ;;
    --verify)
        iso="${2:-}"
        key_dir="${3:-$DEFAULT_KEY_DIR}"
        [[ -f $iso ]] || die "ISO not found: ${iso}"
        iso_dir="$(cd "$(dirname "${iso}")" && pwd)"
        ed_pub="${key_dir}/coustom-ed25519.pub.pem"
        pq_pub="${key_dir}/coustom-mldsa65.pub.pem"

        (cd "${iso_dir}" && sha256sum -c SHA256SUMS)
        [[ -f $ed_pub ]] || die "Missing ${ed_pub}"
        openssl pkeyutl -verify -pubin -inkey "${ed_pub}" -rawin \
            -in "${iso_dir}/SHA256SUMS" -sigfile "${iso_dir}/SHA256SUMS.ed25519.sig"
        echo "Ed25519 signature OK"

        if [[ -f ${iso_dir}/SHA256SUMS.mldsa65.sig ]]; then
            [[ -f $pq_pub ]] || die "Missing ${pq_pub}"
            has_mldsa65 || die "openssl lacks ML-DSA-65 to verify SHA256SUMS.mldsa65.sig"
            openssl pkeyutl -verify -pubin -inkey "${pq_pub}" -rawin \
                -in "${iso_dir}/SHA256SUMS" -sigfile "${iso_dir}/SHA256SUMS.mldsa65.sig"
            echo "ML-DSA-65 signature OK"
        fi
        ;;
    *)
        echo "usage: $0 {--keygen [DIR] | --sign ISO [DIR] | --verify ISO [DIR]}" >&2
        exit 2
        ;;
esac
