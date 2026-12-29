#include "space/CoreAdapter.hpp"
#include "cores/nes/NesMachine.hpp"
#include "cores/nes/Cpu.hpp"
#include "space/Meaning.hpp"
#include "space/Porting.hpp"
#include "space/Session.hpp"

#include <chrono>
#include <stdexcept>

using namespace BMMQ;
using namespace BMMQ::Space;

namespace {
void check(bool ok, const char* reason)
{
    if (!ok) throw std::runtime_error(reason);
}

template<class F>
void reject(F f)
{
    try { f(); } catch (const std::invalid_argument&) { return; }
    throw std::runtime_error("invalid NES evidence accepted");
}

std::vector<uint8_t> cartridge()
{
    // NROM with a trainer. PRG locations should still start at bank 0, offset 0.
    std::vector<uint8_t> rom(528 + 16384 + 8192);
    const uint8_t header[] = {'N','E','S',0x1a,1,1,4};
    std::copy_n(header,sizeof(header),rom.begin());
    const uint8_t code[] = {
        0xa9,0x42,             // LDA #$42
        0x85,0x20,             // STA $20
        0xad,0x20,0x08,        // LDA $0820 (RAM mirror)
        0x8d,0x01,0x20,        // STA PPUMASK
        0x8d,0x00,0x60,        // STA PRG RAM
        0xae,0x00,0x60,        // LDX PRG RAM
        0xe8,                  // INX
        0xd0,0xfd              // BNE INX
    };
    std::copy_n(code,sizeof(code),rom.begin()+528);
    rom[528+0x3ffd]=0x80;
    return rom;
}

void ledger(const Json& doc, const std::vector<uint8_t>& rom)
{
    auto hash=digest(rom);
    Json p={{"version",1},{"revision","0"},{"buildSha256",hash},{"sourceSha256",hash},{"assetSha256",hash},
            {"source",{{"core","nes"},{"size",decimal(rom.size())},{"sha256",hash},{"prgOffset","528"},{"prgBytes","16384"}}},
            {"target",{{"core","gamegear"},{"size","16384"},{"sha256",hash}}},
            {"requiredScenarios",{"boot"}},
            {"model",{{"banks",{0}},{"entryPoints",{"0:8000"}},{"reviewed",false},{"evidence",Json::array()},
                      {"stackBytes",256},{"ramExecution",false}}}};
    for (auto k:{"inventory","contracts","mappings","hardware","controlFlow","verification","supplementalEvidence","assumptions"})
        p[k]=Json::array();
    auto region=[&](unsigned a,unsigned b,unsigned address,const char* kind) {
        p["inventory"].push_back({{"id",decimal(a)},{"offset",decimal(a)},{"length",decimal(b-a)},
            {"sha256",digest(std::span(rom).subspan(a,b-a))},{"kind",kind},{"reviewed",false},
            {"bank",0},{"address",address},{"evidence",Json::array()},{"instructions",Json::array()}});
    };
    region(0,528,0,"header");
    region(528,530,0x8000,"code");
    for (const auto& n:doc["instructions"])
        if (n["address"]==0x8000)
            p["inventory"].back()["instructions"].push_back({{"offset","528"},{"length","2"},{"id",n["id"]},
                {"bytes","a942"},{"location",decimal(location(1,0,0))}});
    region(530,528+16384,0x8002,"data");
    region(528+16384,rom.size(),0,"data");
    Json project=doc;
    attachPorting(project,p);
    check(!checkPorting(project).at("complete").get<bool>(),"unverified port reported complete");
    project["porting"]["source"]["prgOffset"]="16";
    reject([&]{validatePorting(project);});
}
}

static void bankedRam()
{
    std::vector<uint8_t> image(16 + 65536 + 8192);
    const uint8_t header[] = {'N','E','S',26,4,1,0x50,8,0,0,11};
    std::copy_n(header,sizeof(header),image.begin());
    NesMachine machine;
    machine.loadRom(image);
    auto core=makeCoreAdapter(machine);
    auto& cpu=machine.runtimeContext();
    cpu.write8(0x5102,2);
    cpu.write8(0x5103,1);
    cpu.write8(0x5113,15);
    cpu.write8(0x6001,0xa5);
    auto high=core->ramIndex(0x6001);
    check(high<core->ramCapacity()&&high>=65536,"high RAM bank outside snapshot");
    check(core->physicalRamLocation(high)==core->location(0x6001),"wrong bank tag");
    cpu.write8(0x5113,0);
    cpu.write8(0x6001,0x5a);
    uint8_t value=0;
    check(core->ramIndex(0x6001)!=high&&core->physicalRamRead(high,value)&&value==0xa5,"bank alias");
    cpu.write8(0x5114,15);
    check(core->ramIndex(0x8001)==high&&cpu.peek8(0x8001)==0xa5,"upper RAM window");
    cpu.write8(0x5114,0x80);
    check(!core->ram(0x8001),"ROM restored to RAM window");
}

static void instructionEvidence()
{
    auto rom = cartridge();
    const uint8_t code[] = {
        0xa9, 0x11, // LDA #$11
        0xa2, 0xff, // LDX #$ff
        0x8b, 0xff, // XAA #$ff
        0x00, 0xea, // BRK and padding
        0xea,       // continuation
        0x40        // RTI
    };
    std::copy_n(code, sizeof(code), rom.begin() + 528);
    rom[528 + 0x3ffe] = 9;
    rom[528 + 0x3fff] = 0x80;
    NesMachine machine;
    machine.loadRom(rom);
    Session session(machine, rom);
    for (int i = 0; i < 5; ++i) session.step();
    const auto doc = session.document();
    const auto& transfers = doc.at("transfers");
    const auto& brk = transfers.at(3);
    const auto resume = decimal(location(1, 0, 8));
    check(brk.at("flow") == "call" && brk.at("fallthroughLocation") == resume &&
          transfers.at(4).at("targetLocation") == resume, "BRK continuation differs from RTI");
    bool singleByte = false, readsA = false;
    for (const auto& n : doc.at("instructions"))
        if (n.at("id") == brk.at("instruction"))
            singleByte = n.at("length") == 1 && n.at("bytes") == "00";
    check(singleByte, "BRK padding became part of the opcode");
    for (const auto& d : doc.at("dependencies"))
        if (d.at("instruction") == transfers.at(2).at("instruction") &&
            d.at("location") == "r:A" && d.at("access") == "read")
            readsA = d.at("value") == 0x11 &&
                     d.at("supplier").at("instruction") == transfers.at(0).at("instruction");
    check(readsA, "XAA lost the LDA accumulator supplier");
}

int main()
{
    instructionEvidence();
    bankedRam();
    auto rom=cartridge();
    NesMachine a,b;
    a.loadRom(rom);
    b.loadRom(rom);
    Session baseline(a,rom), snapshot(b,rom);
    snapshot.executionMode("snapshot");
    baseline.input(1);
    snapshot.input(1);
    for (int i=0;i<10;++i) {
        baseline.step();
        snapshot.step();
        check(baseline.fingerprint()==snapshot.fingerprint(),"snapshot diverged");
    }
    const auto status=snapshot.executionStatus();
    check(counter(status["snapshotReads"])>=2,"missing work/cartridge RAM snapshot reads");
    auto doc=snapshot.document();
    Project::validate(doc);
    check(doc["core"]=="nes" && doc["gaps"].empty() && doc["instructions"].size()==8,"incomplete NES capture");
    check(doc["inputs"].size()==1 && doc["inputs"][0]["mask"]==1,"input missing");
    check(doc["transfers"].back()["taken"]==true,"branch outcome");
    auto analyzed=analyzeProject(doc);
    check(!analyzed["analysis"]["hardwareFacts"].empty(),"PPU evidence missing");
    check(hardwareDescriptor(location(5,0,0x4017),true,"nes")["category"]=="audio.channel","APU frame counter");
    check(hardwareDescriptor(location(5,0,0x4017),false,"nes")["category"]=="input","controller 2");
    Json symbols={{"schemaVersion",1},{"core","nes"},{"romSha256",digest(rom)},{"sources",Json::array()},
                  {"symbols",Json::array({Json{{"name","reset"},{"location",decimal(location(1,0,0))}}})}};
    importSymbols(doc,symbols,rom);
    symbols["symbols"][0]["location"]=decimal(location(1,1,0));
    reject([&]{importSymbols(doc,symbols,rom);});
    ledger(doc,rom);

    auto checkpoint=std::filesystem::temp_directory_path()/
        ("time-nes-space-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    snapshot.checkpoint(checkpoint);
    snapshot.step();
    const auto next=snapshot.fingerprint();
    snapshot.restore(checkpoint);
    snapshot.step();
    check(next==snapshot.fingerprint(),"restored execution diverged");
    std::filesystem::remove_all(checkpoint);
    snapshot.analyze();
    std::string target;
    for (const auto& n : doc["instructions"])
        if (n["address"] == 0x8010) target = n["id"].get<std::string>();
    check(snapshot.runUntil({{"instruction",target},{"count",2}})["reason"]=="target_reached",
          "bank-aware instruction search failed");
    auto explored = snapshot.autoExplore({{"maxSteps",2},{"maxAttempts",1},{"stepsPerAttempt",2}});
    check(explored["core"]=="nes" && explored["steps"]=="2","automatic replay failed");
    for (unsigned op=0;op<256;++op) {
        std::array<uint8_t,3> code={uint8_t(op),0x20,0x80};
        const auto encoding=NES::decode(code[0]);
        auto info=decodeCore("nes",std::span(code).first(encoding.bytes),0x8000,0x8002);
        check(info.text.starts_with(encoding.mnemonic),"incorrect NES instruction identity");
    }
}
