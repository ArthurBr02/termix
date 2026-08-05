#include "sftp/SFTPWire.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace termix;
using namespace termix::SFTPWire;

using Bytes = std::vector<std::uint8_t>;

// MARK: - Trames

TEST_CASE("Une trame annonce sa longueur, sans se compter elle-même", "[SFTPWire]") {
    const auto packet = initialize();
    // 4 octets de longueur + type + version = 9, la longueur annoncée étant 5.
    REQUIRE(packet.size() == 9);
    REQUIRE(Bytes(packet.begin(), packet.begin() + 4) == Bytes{0, 0, 0, 5});
    REQUIRE(packet[4] == static_cast<std::uint8_t>(Kind::Initialize));
}

TEST_CASE("Un paquet incomplet n'est pas rendu, et rien n'est consommé", "[SFTPWire]") {
    const auto whole = initialize();
    Bytes buffer(whole.begin(), whole.begin() + 6);
    const auto before = buffer;
    const auto result = SFTPWire::packet(buffer);
    REQUIRE(result.ok());
    REQUIRE_FALSE(result.value().has_value());
    REQUIRE(buffer == before);
}

TEST_CASE("Deux paquets collés sont rendus l'un après l'autre", "[SFTPWire]") {
    // Le cas courant : le tuyau ne respecte aucune frontière de message.
    auto buffer = initialize();
    const auto second = path(Kind::Realpath, 7, "/tmp");
    buffer.insert(buffer.end(), second.begin(), second.end());

    const auto first = SFTPWire::packet(buffer);
    const auto next = SFTPWire::packet(buffer);

    REQUIRE(first.ok());
    REQUIRE(first.value().has_value());
    REQUIRE(first.value()->front() == static_cast<std::uint8_t>(Kind::Initialize));
    REQUIRE(next.ok());
    REQUIRE(next.value().has_value());
    REQUIRE(next.value()->front() == static_cast<std::uint8_t>(Kind::Realpath));
    REQUIRE(buffer.empty());

    const auto exhausted = SFTPWire::packet(buffer);
    REQUIRE(exhausted.ok());
    REQUIRE_FALSE(exhausted.value().has_value());
}

TEST_CASE("Un paquet arrivé en deux morceaux se recolle", "[SFTPWire]") {
    const auto whole = path(Kind::Stat, 3, "/etc/hosts");
    Bytes buffer(whole.begin(), whole.begin() + 7);
    auto result = SFTPWire::packet(buffer);
    REQUIRE(result.ok());
    REQUIRE_FALSE(result.value().has_value());

    buffer.insert(buffer.end(), whole.begin() + 7, whole.end());
    result = SFTPWire::packet(buffer);
    REQUIRE(result.ok());
    REQUIRE(result.value().has_value());
    REQUIRE(*result.value() == Bytes(whole.begin() + 4, whole.end()));
}

TEST_CASE("Une longueur aberrante est refusée plutôt que crue", "[SFTPWire]") {
    // Sans cette borne, un octet perdu ferait attendre 4 Gio et bloquerait le transport.
    Bytes buffer{0xFF, 0xFF, 0xFF, 0xFF};
    const auto result = SFTPWire::packet(buffer);
    REQUIRE_FALSE(result.ok());
}

// MARK: - Réponses

TEST_CASE("STATUS porte son code et son message", "[SFTPWire]") {
    Bytes packet{static_cast<std::uint8_t>(Kind::Status)};
    const auto id = encode(std::uint32_t{42});
    const auto code = encode(std::uint32_t{3});
    const auto message = encode(std::string("Permission denied"));
    packet.insert(packet.end(), id.begin(), id.end());
    packet.insert(packet.end(), code.begin(), code.end());
    packet.insert(packet.end(), message.begin(), message.end());

    const auto result = response(packet);
    REQUIRE(result.ok());
    REQUIRE(result.value() ==
            Response::Any{Response::Status{42, StatusCode::PermissionDenied, "Permission denied"}});
}

TEST_CASE("Un STATUS sans message reste lisible", "[SFTPWire]") {
    // Certains serveurs s'arrêtent au code ; le message et la langue sont facultatifs.
    Bytes packet{static_cast<std::uint8_t>(Kind::Status)};
    const auto id = encode(std::uint32_t{1});
    const auto code = encode(std::uint32_t{0});
    packet.insert(packet.end(), id.begin(), id.end());
    packet.insert(packet.end(), code.begin(), code.end());

    const auto result = response(packet);
    REQUIRE(result.ok());
    REQUIRE(result.value() == Response::Any{Response::Status{1, StatusCode::Ok, ""}});
}

TEST_CASE("Un code de statut inconnu vaut échec, pas plantage", "[SFTPWire]") {
    Bytes packet{static_cast<std::uint8_t>(Kind::Status)};
    const auto id = encode(std::uint32_t{1});
    const auto code = encode(std::uint32_t{9999});
    packet.insert(packet.end(), id.begin(), id.end());
    packet.insert(packet.end(), code.begin(), code.end());

    const auto result = response(packet);
    REQUIRE(result.ok());
    const auto* status = std::get_if<Response::Status>(&result.value());
    REQUIRE(status != nullptr);
    REQUIRE(status->code == StatusCode::Failure);
}

TEST_CASE("HANDLE rend des octets bruts, pas du texte", "[SFTPWire]") {
    // Un handle est opaque : il contient volontiers des octets non UTF-8.
    const Bytes handle{0x00, 0xFF, 0x10, 0x80};
    Bytes packet{static_cast<std::uint8_t>(Kind::Handle)};
    const auto id = encode(std::uint32_t{5});
    const auto encodedHandle = encode(handle);
    packet.insert(packet.end(), id.begin(), id.end());
    packet.insert(packet.end(), encodedHandle.begin(), encodedHandle.end());

    const auto result = response(packet);
    REQUIRE(result.ok());
    REQUIRE(result.value() == Response::Any{Response::Handle{5, handle}});
}

TEST_CASE("DATA rend le contenu tel quel", "[SFTPWire]") {
    const Bytes bytes{1, 2, 3, 0, 255};
    Bytes packet{static_cast<std::uint8_t>(Kind::Data)};
    const auto id = encode(std::uint32_t{9});
    const auto encodedBytes = encode(bytes);
    packet.insert(packet.end(), id.begin(), id.end());
    packet.insert(packet.end(), encodedBytes.begin(), encodedBytes.end());

    const auto result = response(packet);
    REQUIRE(result.ok());
    REQUIRE(result.value() == Response::Any{Response::Data{9, bytes}});
}

TEST_CASE("NAME rend chaque entrée avec ses attributs", "[SFTPWire]") {
    Attributes attributes;
    attributes.size = 4096;
    attributes.permissions = 0040755;
    attributes.accessed = 1700000000;
    attributes.modified = 1700000100;

    Bytes packet{static_cast<std::uint8_t>(Kind::Name)};
    const auto append = [&packet](const Bytes& bytes) { packet.insert(packet.end(), bytes.begin(), bytes.end()); };
    append(encode(std::uint32_t{2}));
    append(encode(std::uint32_t{2}));
    append(encode(std::string("srv")));
    append(encode(std::string("drwxr-xr-x  2 root root")));
    append(attributes.encoded());
    append(encode(std::string("note.txt")));
    append(encode(std::string("-rw-r--r--")));
    append(Attributes{}.encoded());

    const auto result = response(packet);
    REQUIRE(result.ok());
    const auto* names = std::get_if<Response::Names>(&result.value());
    REQUIRE(names != nullptr);
    REQUIRE(names->id == 2);
    REQUIRE(names->entries.size() == 2);
    REQUIRE(names->entries[0].filename == "srv");
    REQUIRE(names->entries[0].attributes.size == 4096);
    REQUIRE(names->entries[0].attributes.permissions == 0040755u);
    REQUIRE(names->entries[0].attributes.modified == 1700000100u);
    // Une entrée sans attribut n'est pas une entrée cassée.
    REQUIRE_FALSE(names->entries[1].attributes.size.has_value());
}

TEST_CASE("Les attributs font l'aller-retour", "[SFTPWire]") {
    Attributes attributes;
    attributes.size = 1234;
    attributes.uid = 501;
    attributes.gid = 20;
    attributes.permissions = 0100644;
    attributes.accessed = 1600000000;
    attributes.modified = 1600000001;

    Bytes packet{static_cast<std::uint8_t>(Kind::Attributes)};
    const auto id = encode(std::uint32_t{1});
    const auto encoded = attributes.encoded();
    packet.insert(packet.end(), id.begin(), id.end());
    packet.insert(packet.end(), encoded.begin(), encoded.end());

    const auto result = response(packet);
    REQUIRE(result.ok());
    REQUIRE(result.value() == Response::Any{Response::Attrs{1, attributes}});
}

TEST_CASE("Des attributs étendus ne désynchronisent pas la lecture", "[SFTPWire]") {
    // Le drapeau EXTENDED est suivi de paires de chaînes : les sauter n'est pas facultatif, sinon
    // tout ce qui suit dans le paquet est lu de travers.
    Bytes extended;
    const auto append = [&extended](const Bytes& bytes) { extended.insert(extended.end(), bytes.begin(), bytes.end()); };
    append(encode(std::uint32_t{0x8000'0001}));
    append(encode(std::uint64_t{7}));
    append(encode(std::uint32_t{1}));
    append(encode(std::string("clé")));
    append(encode(std::string("valeur")));

    Bytes packet{static_cast<std::uint8_t>(Kind::Attributes)};
    const auto id = encode(std::uint32_t{4});
    packet.insert(packet.end(), id.begin(), id.end());
    packet.insert(packet.end(), extended.begin(), extended.end());

    const auto result = response(packet);
    REQUIRE(result.ok());
    const auto* attrs = std::get_if<Response::Attrs>(&result.value());
    REQUIRE(attrs != nullptr);
    REQUIRE(attrs->id == 4);
    REQUIRE(attrs->attributes.size == 7);
}

TEST_CASE("Une réponse tronquée est signalée", "[SFTPWire]") {
    Bytes packet{static_cast<std::uint8_t>(Kind::Handle)};
    const auto id = encode(std::uint32_t{1});
    packet.insert(packet.end(), id.begin(), id.end());
    packet.push_back(0);
    packet.push_back(0);

    const auto result = response(packet);
    REQUIRE_FALSE(result.ok());
    REQUIRE(result.error() == WireError::truncated());
}

TEST_CASE("Un type de réponse inconnu est refusé", "[SFTPWire]") {
    const Bytes packet{200, 0, 0, 0, 1};
    REQUIRE_FALSE(response(packet).ok());
}

// MARK: - Requêtes

TEST_CASE("Une requête de chemin porte son identifiant puis son chemin", "[SFTPWire]") {
    const auto packet = path(Kind::Opendir, 12, "/var/log");
    REQUIRE(packet[4] == static_cast<std::uint8_t>(Kind::Opendir));
    REQUIRE(Bytes(packet.begin() + 5, packet.begin() + 9) == encode(std::uint32_t{12}));
    REQUIRE(Bytes(packet.begin() + 9, packet.end()) == encode(std::string("/var/log")));
}

TEST_CASE("Un chemin accentué voyage en UTF-8, longueur en octets", "[SFTPWire]") {
    // La longueur est en octets, pas en caractères : « é » en fait deux.
    const auto packet = path(Kind::Stat, 1, "/tmp/été");
    std::uint32_t length = 0;
    for (int i = 9; i < 13; ++i) length = (length << 8) | packet[static_cast<std::size_t>(i)];
    REQUIRE(length == std::string("/tmp/été").size());
    REQUIRE(length == 10);
}

TEST_CASE("Les drapeaux d'ouverture se combinent", "[SFTPWire]") {
    const std::uint32_t flags = OpenFlags::write | OpenFlags::create | OpenFlags::truncate;
    REQUIRE(flags == 0x1Au);
}

TEST_CASE("Une écriture porte son décalage sur 64 bits", "[SFTPWire]") {
    const auto packet = write(1, Bytes{9}, 0x1'0000'0000, Bytes{7});
    // 4 (longueur) + 1 (type) + 4 (id) + 4+1 (handle) = 14, puis 8 octets de décalage.
    REQUIRE(Bytes(packet.begin() + 14, packet.begin() + 22) == Bytes{0, 0, 0, 1, 0, 0, 0, 0});
}
