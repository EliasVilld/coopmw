#include "SecretStore.hpp"

#include <cstdint> // Base64.h needs it

#include <Base64.h>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <wincrypt.h>
#ifdef _MSC_VER
#pragma comment(lib, "crypt32.lib")
#endif
#endif

namespace mwmp
{
    bool SecretStore::available()
    {
#ifdef _WIN32
        return true;
#else
        return false;
#endif
    }

    std::string SecretStore::protect(const std::string& value, const std::string& entropy)
    {
#ifdef _WIN32
        if (value.empty())
            return std::string();
        DATA_BLOB in{ static_cast<DWORD>(value.size()), reinterpret_cast<BYTE*>(const_cast<char*>(value.data())) };
        DATA_BLOB extra{ static_cast<DWORD>(entropy.size()),
            reinterpret_cast<BYTE*>(const_cast<char*>(entropy.data())) };
        DATA_BLOB out{};
        if (!CryptProtectData(&in, L"TES3MP character", &extra, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out))
            return std::string();
        const std::string blob(reinterpret_cast<const char*>(out.pbData), out.cbData);
        LocalFree(out.pbData);
        return Base64::Base64::Encode(blob);
#else
        (void)value;
        (void)entropy;
        return std::string();
#endif
    }

    std::string SecretStore::unprotect(const std::string& stored, const std::string& entropy)
    {
#ifdef _WIN32
        std::string blob;
        if (stored.empty() || !Base64::Base64::Decode(stored, blob).empty() || blob.empty())
            return std::string();
        DATA_BLOB in{ static_cast<DWORD>(blob.size()), reinterpret_cast<BYTE*>(blob.data()) };
        DATA_BLOB extra{ static_cast<DWORD>(entropy.size()),
            reinterpret_cast<BYTE*>(const_cast<char*>(entropy.data())) };
        DATA_BLOB out{};
        if (!CryptUnprotectData(&in, nullptr, &extra, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out))
            return std::string();
        std::string value(reinterpret_cast<const char*>(out.pbData), out.cbData);
        SecureZeroMemory(out.pbData, out.cbData);
        LocalFree(out.pbData);
        return value;
#else
        (void)stored;
        (void)entropy;
        return std::string();
#endif
    }
}
