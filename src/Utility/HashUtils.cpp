// -- includes -----
#include "HashUtils.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <vector>

#if defined WIN32 || defined _WIN32 || defined WINCE
#include <windows.h>
// bcrypt.h has to follow windows.h
#include <bcrypt.h>
#elif defined(__APPLE__)
#include <CommonCrypto/CommonDigest.h>
#else
#include <openssl/evp.h>
#endif

namespace
{
// Big enough that a multi-gigabyte file is not read in tiny pieces, small
// enough to stay off the stack and out of the way.
constexpr size_t k_hashReadChunkBytes= 1024 * 1024;

constexpr size_t k_sha256DigestBytes= 32;

std::string toLowerHex(const unsigned char* bytes, size_t byteCount)
{
	static const char* k_hexDigits= "0123456789abcdef";

	std::string hex;
	hex.reserve(byteCount * 2);
	for (size_t i= 0; i < byteCount; ++i)
	{
		hex.push_back(k_hexDigits[bytes[i] >> 4]);
		hex.push_back(k_hexDigits[bytes[i] & 0x0F]);
	}

	return hex;
}

// One SHA256 computation over bytes fed in pieces, through the platform's
// own implementation: CNG on Windows and OpenSSL's libcrypto elsewhere.
class Sha256Hasher
{
public:
	Sha256Hasher();
	~Sha256Hasher();

	Sha256Hasher(const Sha256Hasher&)= delete;
	Sha256Hasher& operator=(const Sha256Hasher&)= delete;

	// False once any step has failed, after which update and finish do nothing
	bool isValid() const { return m_bValid; }

	bool update(const unsigned char* bytes, size_t byteCount);

	// The digest as lowercase hex, or an empty string on failure
	std::string finish();

private:
	bool m_bValid= false;
#if defined WIN32 || defined _WIN32 || defined WINCE
	BCRYPT_ALG_HANDLE m_algorithm= nullptr;
	BCRYPT_HASH_HANDLE m_hash= nullptr;
#elif defined(__APPLE__)
	CC_SHA256_CTX m_context= {};
#else
	EVP_MD_CTX* m_context= nullptr;
#endif
};

#if defined WIN32 || defined _WIN32 || defined WINCE
// BCryptHashData takes a 32-bit length
constexpr size_t k_maxUpdateBytes= 0x40000000;

Sha256Hasher::Sha256Hasher()
{
	m_bValid= BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&m_algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0))
			  && BCRYPT_SUCCESS(BCryptCreateHash(m_algorithm, &m_hash, nullptr, 0, nullptr, 0, 0));
}

Sha256Hasher::~Sha256Hasher()
{
	if (m_hash != nullptr)
		BCryptDestroyHash(m_hash);
	if (m_algorithm != nullptr)
		BCryptCloseAlgorithmProvider(m_algorithm, 0);
}

bool Sha256Hasher::update(const unsigned char* bytes, size_t byteCount)
{
	for (size_t offset= 0; m_bValid && offset < byteCount;)
	{
		const size_t chunkBytes= (std::min)(byteCount - offset, k_maxUpdateBytes);
		m_bValid= BCRYPT_SUCCESS(BCryptHashData(m_hash, const_cast<PUCHAR>(bytes + offset), (ULONG)chunkBytes, 0));
		offset+= chunkBytes;
	}

	return m_bValid;
}

std::string Sha256Hasher::finish()
{
	if (!m_bValid)
		return std::string();

	unsigned char digest[k_sha256DigestBytes]= {};
	m_bValid= false;
	if (!BCRYPT_SUCCESS(BCryptFinishHash(m_hash, digest, (ULONG)sizeof(digest), 0)))
		return std::string();

	return toLowerHex(digest, sizeof(digest));
}
#elif defined(__APPLE__)
// CC_SHA256_Update takes a 32-bit length
constexpr size_t k_maxUpdateBytes= 0x40000000;

Sha256Hasher::Sha256Hasher() { m_bValid= CC_SHA256_Init(&m_context) == 1; }

Sha256Hasher::~Sha256Hasher() {}

bool Sha256Hasher::update(const unsigned char* bytes, size_t byteCount)
{
	for (size_t offset= 0; m_bValid && offset < byteCount;)
	{
		const size_t chunkBytes= (std::min)(byteCount - offset, k_maxUpdateBytes);
		m_bValid= CC_SHA256_Update(&m_context, bytes + offset, (CC_LONG)chunkBytes) == 1;
		offset+= chunkBytes;
	}

	return m_bValid;
}

std::string Sha256Hasher::finish()
{
	if (!m_bValid)
		return std::string();

	unsigned char digest[k_sha256DigestBytes]= {};
	m_bValid= false;
	if (CC_SHA256_Final(digest, &m_context) != 1)
		return std::string();

	return toLowerHex(digest, sizeof(digest));
}
#else
Sha256Hasher::Sha256Hasher()
{
	m_context= EVP_MD_CTX_new();
	m_bValid= m_context != nullptr && EVP_DigestInit_ex(m_context, EVP_sha256(), nullptr) == 1;
}

Sha256Hasher::~Sha256Hasher()
{
	if (m_context != nullptr)
		EVP_MD_CTX_free(m_context);
}

bool Sha256Hasher::update(const unsigned char* bytes, size_t byteCount)
{
	if (m_bValid && byteCount > 0)
		m_bValid= EVP_DigestUpdate(m_context, bytes, byteCount) == 1;

	return m_bValid;
}

std::string Sha256Hasher::finish()
{
	if (!m_bValid)
		return std::string();

	unsigned char digest[EVP_MAX_MD_SIZE];
	unsigned int digestLength= 0;
	m_bValid= false;
	if (EVP_DigestFinal_ex(m_context, digest, &digestLength) != 1 || digestLength != k_sha256DigestBytes)
		return std::string();

	return toLowerHex(digest, digestLength);
}
#endif // WIN32
} // namespace

namespace HashUtils
{
std::string sha256Bytes(const unsigned char* bytes, size_t byteCount)
{
	Sha256Hasher hasher;
	hasher.update(bytes, byteCount);

	return hasher.finish();
}

std::string sha256File(const std::filesystem::path& filePath, const std::atomic<bool>* cancelFlag)
{
	std::ifstream file(filePath, std::ios::binary);
	if (!file.is_open())
		return std::string();

	Sha256Hasher hasher;
	std::vector<char> chunk(k_hashReadChunkBytes);
	while (file && hasher.isValid())
	{
		if (cancelFlag != nullptr && cancelFlag->load())
			return std::string();

		file.read(chunk.data(), (std::streamsize)chunk.size());
		const std::streamsize bytesRead= file.gcount();
		if (bytesRead > 0)
			hasher.update((const unsigned char*)chunk.data(), (size_t)bytesRead);
	}

	// A read that stopped short of the end of the file is a failure, not a digest
	if (!file.eof())
		return std::string();

	return hasher.finish();
}

bool verifyFileSha256(const std::filesystem::path& filePath, const std::string& expectedSha256,
					  const std::atomic<bool>* cancelFlag)
{
	// A source that publishes no hash still has its size checked by the caller;
	// treat the absent expectation as nothing to compare rather than a failure.
	if (expectedSha256.empty())
		return true;

	const std::string actual= sha256File(filePath, cancelFlag);
	if (actual.empty())
		return false;

	std::string expected= expectedSha256;
	std::transform(expected.begin(), expected.end(), expected.begin(),
				   [](unsigned char c) { return (char)std::tolower(c); });

	return actual == expected;
}
}; // namespace HashUtils
