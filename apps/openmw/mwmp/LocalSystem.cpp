#include "LocalSystem.hpp"
#include "Main.hpp"
#include "Networking.hpp"

#include <extern/PicoSHA2/picosha2.h>

using namespace mwmp;

LocalSystem::LocalSystem()
{

}

LocalSystem::~LocalSystem()
{

}

Networking *LocalSystem::getNetworking()
{
    return mwmp::Main::get().getNetworking();
}

std::string LocalSystem::hashPassword(const std::string &password)
{
    const std::string hash = picosha2::hash256_hex_string(password);
    return picosha2::hash256_hex_string(hash + picosha2::hash256_hex_string(picosha2::hash256_hex_string(hash)));
}

void LocalSystem::setSignIn(const std::string &name, uint8_t intent, const std::string &password)
{
    playerName = name;
    connectIntent = intent;
    signIn = SignIn();
    passwordHash = intent == IntentLegacy ? std::string() : hashPassword(password);
}

void LocalSystem::setSignInHash(const std::string &name, uint8_t intent, const std::string &hash)
{
    setSignIn(name, intent, "");
    passwordHash = hash;
}

void LocalSystem::setSignInPassword(const std::string &password)
{
    passwordHash = hashPassword(password);
}

void LocalSystem::clearSignIn()
{
    setSignIn("", IntentLegacy, "");
}

std::string LocalSystem::signInProof(const std::string &salt, const std::string &nonce) const
{
    const std::string salted = picosha2::hash256_hex_string(passwordHash + salt);
    if (connectIntent == IntentCreate)
        return salted;
    return picosha2::hash256_hex_string(salted + nonce);
}
