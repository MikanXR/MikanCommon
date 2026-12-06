#!/usr/bin/env bash
# Fetches what an application needs beside ONNX Runtime to run a session on an NVIDIA
# card, into a folder it is looked for in: the application's own folder, or the nvidia
# folder the applications of a package share. That is ONNX Runtime's CUDA provider
# library, from the runtime's GPU package on nuget.org, and the NVIDIA libraries the
# provider loads, from NVIDIA's own redistributable archives.
#
# Usage: fetch-nvidia.sh [<manifest> [<destination> [<license folder>]]]
#   <manifest>        the archives to fetch, one per line: sha256, size in bytes, address.
#                     Defaults to nvidia-runtime.txt beside this script, else runtime.txt.
#   <destination>     the folder the libraries go to. Defaults to this script's folder.
#   <license folder>  the folder each NVIDIA archive's license text goes to, named for
#                     its archive. Defaults to nvidia-licenses under the destination.
#
# Each archive is checked against its sha256 before anything is taken from it. The
# libraries are kept unchanged, NVIDIA's under the versioned names the loader asks for
# with the links between those names. The destination gains nothing until every archive
# has been fetched and checked, so a run that fails leaves it as it was.
#
# The NVIDIA libraries are under the license each of their archives carries, which the
# license folder then holds. Fetching them is accepting that license. The provider
# library is part of ONNX Runtime, under the license the application ships for it.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

MANIFEST="${1:-}"
if [[ -z "${MANIFEST}" ]]; then
	MANIFEST="${SCRIPT_DIR}/nvidia-runtime.txt"
	if [[ ! -f "${MANIFEST}" ]]; then
		MANIFEST="${SCRIPT_DIR}/runtime.txt"
	fi
fi
DESTINATION="${2:-${SCRIPT_DIR}}"
LICENSE_DIR="${3:-${DESTINATION}/nvidia-licenses}"

if [[ ! -f "${MANIFEST}" ]]; then
	echo "fetch-nvidia: no manifest at ${MANIFEST}" >&2
	exit 1
fi

for tool in tar xz unzip sha256sum; do
	if ! command -v "${tool}" > /dev/null; then
		echo "fetch-nvidia: ${tool} is needed and is not installed" >&2
		exit 1
	fi
done

# Either downloader does, since a distro installs one or the other
if command -v curl > /dev/null; then
	DOWNLOADER="curl"
elif command -v wget > /dev/null; then
	DOWNLOADER="wget"
else
	echo "fetch-nvidia: curl or wget is needed and neither is installed" >&2
	exit 1
fi

# download <url> <output file>
download()
{
	if [[ "${DOWNLOADER}" == "curl" ]]; then
		curl --fail --location --retry 3 --silent --show-error --output "$2" "$1"
	else
		wget --quiet --tries=3 --output-document="$2" "$1"
	fi
}

mkdir -p "${DESTINATION}"
STAGE_DIR="$(mktemp -d "${DESTINATION}/.fetch-nvidia.XXXXXX")"
trap 'rm -rf "${STAGE_DIR}"' EXIT
mkdir "${STAGE_DIR}/src" "${STAGE_DIR}/licenses" "${STAGE_DIR}/provider"

# Where the runtime's package holds its CUDA provider library
PROVIDER_ENTRY="runtimes/linux-x64/native/libonnxruntime_providers_cuda.so"

while read -r sha256 size url; do
	# A blank line or a comment
	if [[ -z "${sha256}" || "${sha256}" == \#* ]]; then
		continue
	fi

	archive_file="$(basename "${url}")"
	archive_name="${archive_file%.tar.xz}"
	archive_name="${archive_name%.nupkg}"
	archive_path="${STAGE_DIR}/${archive_file}"

	echo "fetch-nvidia: ${archive_name} ($((size / 1048576)) MiB)"
	download "${url}" "${archive_path}"

	if ! echo "${sha256}  ${archive_path}" | sha256sum --check --status; then
		echo "fetch-nvidia: ${archive_name} does not match its sha256, so nothing is taken from it" >&2
		exit 1
	fi

	if [[ "${archive_file}" == *.nupkg ]]; then
		# The runtime's package: the provider library alone, since the application
		# carries the runtime itself
		unzip -q -j "${archive_path}" "${PROVIDER_ENTRY}" -d "${STAGE_DIR}/provider"
	else
		tar -xJf "${archive_path}" -C "${STAGE_DIR}/src" --wildcards '*/lib/*.so*' '*/LICENSE'
		cp "${STAGE_DIR}/src/${archive_name}/LICENSE" "${STAGE_DIR}/licenses/${archive_name}.txt"
	fi
	rm "${archive_path}"
done < "${MANIFEST}"

# The unversioned names and the stubs are for linking, which nothing here does. FFTW's
# interface and NVBLAS are libraries the provider does not load.
find "${STAGE_DIR}/src" -name '*.so' -delete
find "${STAGE_DIR}/src" -path '*/stubs/*' -delete
find "${STAGE_DIR}/src" \( -name 'libcufftw.so*' -o -name 'libnvblas.so*' \) -delete

mkdir -p "${LICENSE_DIR}"
# A provider library already in place may be a link to the shared copy, which the move
# replaces and does not write through
find "${STAGE_DIR}/provider" -type f -exec mv -f {} "${DESTINATION}/" \;
find "${STAGE_DIR}/src" -path '*/lib/*.so.*' -exec mv -f {} "${DESTINATION}/" \;
find "${STAGE_DIR}/licenses" -name '*.txt' -exec mv -f {} "${LICENSE_DIR}/" \;

echo "fetch-nvidia: the libraries are in ${DESTINATION}, NVIDIA's licenses in ${LICENSE_DIR}"
