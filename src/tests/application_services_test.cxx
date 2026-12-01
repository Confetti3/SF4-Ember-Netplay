#include "../platform/ApplicationServices.hxx"
#include "../platform/ReplayFiles.hxx"
#include "../common/sf4e__NetUtil.hxx"
#include "../common/Localization.hxx"
#include "../common/ReplayImportQueue.hxx"
#include <windows.h>
#include <atomic>
#include <memory>
#include <optional>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <cstdlib>
#include "test_support.hxx"
#include "temp_root.hxx"
#include "report_transport_tests.hxx"
#include "report_workflow_tests.hxx"
int main() {
    report_transport_tests::Run();
    namespace fs = std::filesystem;
    using namespace sf4e::platform;
    const auto root = MakeTempRoot(L"ember-services-test-");
    report_workflow_tests::Run(root);
    {
        // Routes reduce to a category before they reach logs or exports.
        CHECK(sf4e::ClassifyRoute("direct")==sf4e::RouteKind::Direct);
        CHECK(sf4e::ClassifyRoute("relay:use1")==sf4e::RouteKind::Relayed && sf4e::ClassifyRoute("relay:other")==sf4e::RouteKind::Relayed);
        CHECK(sf4e::ClassifyRoute("unavailable")==sf4e::RouteKind::Unknown && sf4e::ClassifyRoute("")==sf4e::RouteKind::Unknown);
        // The helper sends only a class and a region, never an address, so an
        // address-shaped route from an older helper reads as unknown.
        CHECK(sf4e::ClassifyRoute("ip:203.0.113.7:45760")==sf4e::RouteKind::Unknown);
        CHECK(sf4e::ClassifyRoute("direct:1")==sf4e::RouteKind::Unknown);
        // A relayed route reads as a region code; anything but a known code reads as "other".
        CHECK(sf4e::RelayRegion("relay:use1")=="use1");
        CHECK(sf4e::RelayRegion("relay:usw1")=="usw1");
        CHECK(sf4e::RelayRegion("relay:euc1")=="euc1");
        CHECK(sf4e::RelayRegion("relay:aps1")=="aps1");
        CHECK(sf4e::RelayRegion("relay:n0use1")=="n0use1" && sf4e::RelayRegion("relay:n0euc1")=="n0euc1");
        CHECK(std::string(sf4e::RelayNameKey("n0use1"))=="network.relay_n0use1" && std::string(sf4e::RelayNameKey("n0euc1"))=="network.relay_n0euc1");
        CHECK(sf4e::RelayRegion("relay:other")=="other");
        CHECK(sf4e::RelayRegion("relay:https://use1-1.relay.n0.iroh.link./")=="other");
        CHECK(sf4e::RelayRegion("relay:use1 ")=="other" && sf4e::RelayRegion("relay:USE1")=="other");
        CHECK(sf4e::RelayRegion("relay:")=="other");
        CHECK(sf4e::RelayRegion("direct").empty() && sf4e::RelayRegion("ip:203.0.113.7:45760").empty() &&
            sf4e::RelayRegion("unavailable").empty() && sf4e::RelayRegion("").empty());
        CHECK(sf4e::NormalizeRelayRegion("euc1")=="euc1" && sf4e::NormalizeRelayRegion("")=="" &&
            sf4e::NormalizeRelayRegion("https://use1-1.relay.n0.iroh.link./")=="other");
        ApplicationServices service(root.wstring(), {}, replays::ArchivePath()); DiagnosticsView view;
        CHECK(!service.Request(ServiceAction::None));
        CHECK(!service.SendReport({"A problem",false}));
        CHECK(!service.Request(ServiceAction::SendReport));
        CHECK(!service.Request(ServiceAction::ReportCrash));
        {
            // Ember's links: Discord, Ko-fi, the website, its guides and Twitter, in that order, each a plain https
            // address with no tracking parameters and with its words in the catalog. Home's header draws all but the
            // guides, whose mark would repeat the website's.
            const char* const order[] = {"discord", "kofi", "website", "guides", "twitter"};
            CHECK(Links().size() == 5);
            for (std::size_t i = 0; i < Links().size(); ++i) {
                const Link& link = Links()[i];
                const std::string address = link.address;
                CHECK(std::string(link.id) == order[i] && FindLink(order[i]) == &link);
                CHECK(!address.empty() && address.find("://") == std::string::npos && address.find('?') == std::string::npos &&
                    address.find('#') == std::string::npos && address.find(' ') == std::string::npos && address.find('.') != std::string::npos);
                CHECK(std::string(sf4e::loc::T(link.label)) != link.label && std::string(sf4e::loc::T(link.detail)) != link.detail);
                CHECK(std::string(sf4e::loc::Tf(link.detail, link.address)).find(address) != std::string::npos);
                for (std::size_t j = 0; j < i; ++j) CHECK(std::string(Links()[j].id) != link.id && std::string(Links()[j].address) != address);
            }
            CHECK(std::string(Links()[1].address) == "ko-fi.com/confetti3" && std::string(Links()[2].address) == "embernetplay.link" &&
                std::string(Links()[3].address) == "embernetplay.link/docs" && Links()[3].places == sf4e::platform::LinkPlaces::AboutOnly &&
                std::string(Links()[4].address) == "x.com/kabiefox");
            CHECK(FindLink("") == nullptr && FindLink("discord ") == nullptr && FindLink("https://discord.gg") == nullptr);
            // A link opens only through OpenLink with a link of the table; a request by name or address is refused.
            CHECK(!service.Request(ServiceAction::OpenLink) && !service.Request(ServiceAction::OpenLink, {}, L"discord") && !service.Request(ServiceAction::OpenLink, {}, L"https://x.com/kabiefox"));
            CHECK(service.Snapshot().lastAction == ServiceAction::None && service.Snapshot().lastLink == nullptr);
            // The three messages are shared: the address is the only part that names the link.
            CHECK(sf4e::loc::Tf("services.opening_link", "x.com/kabiefox") == "Opening x.com/kabiefox in your browser...");
            CHECK(sf4e::loc::Tf("services.link_failed", "x.com/kabiefox") == "Could not open a browser. Visit x.com/kabiefox.");
            CHECK(std::string(sf4e::loc::T("services.link_opened")) == "Opened in your browser. Switch to it.");
        }
        CHECK(sf4e::HttpPostReport("github.com","multipart/form-data","body",{}).request.error==sf4e::HttpErrorKind::InvalidArgs);
        CHECK(sf4e::HttpPostReport("embernetplay.link.evil","multipart/form-data","body",{}).request.error==sf4e::HttpErrorKind::InvalidArgs);
        CHECK(sf4e::HttpPostReport("embernetplay.link","multipart/form-data","body",[]{return true;}).cancelled);
        CHECK(std::string(sf4e::ReportIntakeHost)=="embernetplay.link"&&std::string(sf4e::ReportIntakePath)=="/report/v1");
        view.probeState=4; view.probeFailure=8;
        CHECK(DescribeDiagnostics(view).find("Check rejection: Seat or table revision changed")!=std::string::npos);
        view.probeFailure=999;
        CHECK(DescribeDiagnostics(view).find("Check rejection: Unavailable")!=std::string::npos);
        view.probeState=0; view.probeFailure=0;
        for (int i=0;i<40;++i) { view.room=i%5; service.Observe(view); }
        CHECK(service.Snapshot().connectionHistory.size()==16);
        view.probeState=2;view.probeRoute=sf4e::RouteKind::Direct;view.p95Us=45000;view.replies=96;view.missed=4;view.directLinks=3;
        view.room=999; CHECK(DescribeDiagnostics(view).find("Room: Unavailable")!=std::string::npos);
        // The home relay and network class are named as codes and words, never an address.
        CHECK(DescribeNetwork(view)=="Home relay: none | Network: checking | UDP: unknown | Captive portal: no");
        {
            auto network=view; network.probeRoute=sf4e::RouteKind::Relayed; network.probeRelay="euc1";
            network.netReport.reported=true; network.netReport.relay="use1"; network.netReport.relayConnected=true;
            network.netReport.nat=sf4e::NatClass::Strict; network.netReport.udp=true;
            const auto text=DescribeDiagnostics(network);
            CHECK(text.find("Measured route: Relayed via euc1")!=std::string::npos);
            CHECK(DescribeNetwork(network)=="Home relay: use1 (connected) | Network: strict NAT | UDP: yes | Captive portal: no");
            network.netReport.relayConnected=false; network.netReport.nat=sf4e::NatClass::NoUdp; network.netReport.udp=false;
            CHECK(DescribeNetwork(network).find("Home relay: use1 (not connected) | Network: UDP blocked | UDP: no")==0);
            CHECK(text.find("http")==std::string::npos && text.find("relay.n0")==std::string::npos);
        }
        view.udpPort=45760;
        CHECK(service.Request(ServiceAction::ExportDiagnostics,view));
        const auto deadline=GetTickCount64()+5000;
        while(service.Snapshot().pending && GetTickCount64()<deadline) Sleep(1);
        CHECK(!service.Snapshot().pending);
        std::ifstream input(root/L"ember-diagnostics.txt");
        const std::string contents{std::istreambuf_iterator<char>(input),{}};
        CHECK(contents.size()<8192 && contents.find("Ping: Unavailable")!=std::string::npos);
        CHECK(contents.find("Room: Unavailable")!=std::string::npos);
        CHECK(contents.find("Measured route: Direct")!=std::string::npos);
        CHECK(contents.find("Replies/missed: 96/4")!=std::string::npos);
        CHECK(contents.find("Gameplay direct/relay links: 3/0")!=std::string::npos);
        CHECK(contents.find("\nUDP port: 45760\n")!=std::string::npos);
        CHECK(contents.find("CPU timing: unavailable")!=std::string::npos);
        CHECK(contents.find("Recovery checkpoint builds (current room lifetime): Unavailable")!=std::string::npos);
        service.Observe(view);
        const auto history=service.Snapshot().connectionHistory;
        view.performanceEnabled=true; view.selectedDelay=2;
        view.TimingAt(DiagnosticTiming::OuterTick)={600,4,3.5,31.0};
        view.TimingAt(DiagnosticTiming::RoomRuntime)={600,0,0.2,1.0};
        view.TimingAt(DiagnosticTiming::SessionClientStep)={600,1,0.3,26.0};
        view.TimingAt(DiagnosticTiming::SessionServerStep)={600,2,0.4,27.0};
        view.TimingAt(DiagnosticTiming::GgpoIdle)={600,3,0.5,28.0};
        view.TimingAt(DiagnosticTiming::RollbackCallback)={12,0,0.6,2.0};
        view.TimingAt(DiagnosticTiming::SaveState)={12,0,0.7,3.0};
        view.TimingAt(DiagnosticTiming::LoadState)={12,0,0.8,4.0};
        view.TimingAt(DiagnosticTiming::PacingWait)={600,0,0.9,5.0};
        view.TimingAt(DiagnosticTiming::FreeState)={600,0,1.1,6.0};
        view.TimingAt(DiagnosticTiming::VfxRestore)={24,0,1.2,7.0};
        view.recoveryCheckpointBuildsAvailable=true; view.recoveryCheckpointBuilds=42;
        view.rollbackCallbacks=12; view.predictionStalls=3; view.predictionSkippedFrames=5;
        view.udpPort.reset();
        service.Observe(view);
        CHECK(service.Snapshot().connectionHistory==history);
        CHECK(service.Request(ServiceAction::ExportDiagnostics,view));
        const auto performanceDeadline=GetTickCount64()+5000;
        while(service.Snapshot().pending&&GetTickCount64()<performanceDeadline)Sleep(1);
        CHECK(!service.Snapshot().pending);
        std::ifstream performanceInput(root/L"ember-diagnostics.txt");
        const std::string performance{std::istreambuf_iterator<char>(performanceInput),{}};
        CHECK(performance.find("not displayed FPS")!=std::string::npos);
        CHECK(performance.find("Outer tick: samples=600 mean_ms=3.5 max_ms=31 over_25ms=4")!=std::string::npos);
        CHECK(performance.find("Room runtime: samples=600 mean_ms=0.2")!=std::string::npos);
        CHECK(performance.find("Session-client step: samples=600 mean_ms=0.3")!=std::string::npos);
        CHECK(performance.find("Session-server step: samples=600 mean_ms=0.4")!=std::string::npos);
        CHECK(performance.find("GGPO idle: samples=600 mean_ms=0.5")!=std::string::npos);
        CHECK(performance.find("Rollback callback: samples=12 mean_ms=0.6")!=std::string::npos);
        CHECK(performance.find("Save state: samples=12 mean_ms=0.7")!=std::string::npos);
        CHECK(performance.find("Load state: samples=12 mean_ms=0.8")!=std::string::npos);
        CHECK(performance.find("Pacing wait: samples=600 mean_ms=0.9")!=std::string::npos);
        CHECK(performance.find("Free state: samples=600 mean_ms=1.1")!=std::string::npos);
        CHECK(performance.find("VFX restore: samples=24 mean_ms=1.2")!=std::string::npos);
        CHECK(performance.find("Recovery checkpoint builds (current room lifetime): 42")!=std::string::npos);
        CHECK(performance.find("Prediction stalls: 3 | Prediction-skipped frames: 5")!=std::string::npos);
        CHECK(performance.find("Selected input delay: 2 frames")!=std::string::npos);
        CHECK(performance.find("\nUDP port: Unavailable\nHome relay: none | Network: checking")!=std::string::npos);
        CHECK(performance.size()<8192);
        // Export is constructed from this typed allowlist, never arbitrary logs/settings.
        for(const auto* forbidden:{"invitation","capability","identity","arbitrary log"}) {
            CHECK(contents.find(forbidden)==std::string::npos);
            CHECK(performance.find(forbidden)==std::string::npos);
        }
        // Show in folder opens only a folder of the replay archive: a file
        // elsewhere, one that climbs out of it, or none is refused, and
        // nothing is opened.
        const auto climbing=(replays::ArchivePath()/L".."/L"elsewhere.emberreplay").wstring();
        for(const std::wstring outside:{std::wstring(L"C:\\Windows\\win.ini"),climbing,std::wstring()}){
            CHECK(service.Request(ServiceAction::ShowReplayFile,{},outside));
            const auto folderDeadline=GetTickCount64()+5000;
            while(service.Snapshot().pending&&GetTickCount64()<folderDeadline)Sleep(1);
            const auto shown=service.Snapshot();
            CHECK(!shown.pending&&!shown.succeeded&&shown.lastAction==ServiceAction::ShowReplayFile&&!shown.message.empty());
        }
        // Import replay's picker runs on a thread of its own: what the player picks is taken
        // as UTF-8 paths, a cancel as none, and full screen refuses it.
        {
            ServiceHooks hooks; std::vector<std::wstring> answer{L"C:\\dl\\a.emberreplay",L"C:\\dl\\p.emberpack"};
            hooks.pickReplays=[&]{return answer;};
            ApplicationServices picker(root.wstring(),hooks);
            CHECK(picker.Snapshot().canPickFiles&&!picker.Snapshot().picking&&picker.Picker().Take().empty());
            for(int round=1;round<=2;++round){
                CHECK(picker.Request(ServiceAction::PickReplays));
                const auto pickDeadline=GetTickCount64()+5000;
                while(picker.Snapshot().picking&&GetTickCount64()<pickDeadline)Sleep(1);
                CHECK(!picker.Snapshot().picking&&!picker.Snapshot().pending);
                const auto picked=picker.Picker().Take();
                const std::vector<std::string> both{"C:\\dl\\a.emberreplay","C:\\dl\\p.emberpack"};
                CHECK(round==1?picked==both:picked.empty());
                CHECK(picker.Picker().Take().empty());
                answer.clear();
            }
            picker.Picker().SetDisplay(nullptr,true);
            CHECK(!picker.Snapshot().canPickFiles&&!picker.Request(ServiceAction::PickReplays));
            picker.Picker().SetDisplay(nullptr,false);
            CHECK(picker.Snapshot().canPickFiles);
        }
        // An open picker blocks nothing else: only one is open at a time, but diagnostics (and with
        // them reports, updates and the rest of the worker) go on, and ending the service does not
        // wait for the dialog.
        {
            auto release=std::make_shared<std::atomic<bool>>(false);
            ServiceHooks hooks;
            hooks.pickReplays=[release]{while(!release->load())Sleep(1);return std::vector<std::wstring>{L"C:\\dl\\late.emberreplay"};};
            const auto started=GetTickCount64();
            {
                ApplicationServices picker(root.wstring(),hooks);
                CHECK(picker.Request(ServiceAction::PickReplays)&&picker.Snapshot().picking);
                CHECK(!picker.Request(ServiceAction::PickReplays));
                DiagnosticsView view;
                CHECK(picker.Request(ServiceAction::ExportDiagnostics,view));
                const auto openDeadline=GetTickCount64()+5000;
                while(picker.Snapshot().pending&&GetTickCount64()<openDeadline)Sleep(1);
                CHECK(!picker.Snapshot().pending&&picker.Snapshot().picking);
                CHECK(picker.Picker().Take().empty());
            }
            // The service ended with the dialog open: it was let go after a short wait, not waited for.
            CHECK(GetTickCount64()-started<4000);
            release->store(true);
            Sleep(20);
        }
        // The one queue the picker, a drop and a link share: replay and pack files only, in order, no
        // more than the most; a batch is reported when its last file is answered, however long that
        // takes, and files added meanwhile are part of it.
        {
            using sf4e::replay_import::Queue;
            Queue queue;
            CHECK(queue.Add({"C:\\dl\\notes.txt","C:\\dl\\a.emberreplay","relative.emberreplay","C:\\dl\\p.emberpack"})==2);
            CHECK(queue.Waiting()==2&&queue.Batches()==1);
            CHECK(queue.Next()==std::optional<std::string>("C:\\dl\\a.emberreplay"));
            CHECK(!queue.Answered(3));                       // a pack still waits
            CHECK(queue.Add({"D:\\x\\d.usf4replay"})==1&&queue.Batches()==1);
            CHECK(queue.Next()==std::optional<std::string>("C:\\dl\\p.emberpack"));
            CHECK(!queue.Answered(0));                       // not a whole pack
            CHECK(queue.Next()==std::optional<std::string>("D:\\x\\d.usf4replay"));
            const auto batch=queue.Answered(2);
            CHECK(batch&&batch->files==3&&batch->failed==1&&batch->held==5);
            CHECK(queue.Waiting()==0&&!queue.Next());
            CHECK(queue.Add({"C:\\dl\\n.emberreplay"})==1&&queue.Batches()==2);
            std::vector<std::string> many;
            for(int i=0;i<100;++i)many.push_back("C:\\dl\\"+std::to_string(i)+".emberreplay");
            CHECK(queue.Add(many)==sf4e::replay_import::kMostWaiting-1&&queue.Waiting()==sf4e::replay_import::kMostWaiting);
        }
        // Files left out are counted, not lost without a word: by the batch they were handed over with, or, when
        // none of them could join one, as a batch of their own that is reported once and ends.
        {
            using sf4e::replay_import::Queue;
            const std::string unc="\\\\server\\share\\a.emberreplay",extended="\\\\?\\C:\\dl\\b.emberreplay",tooLong="C:\\"+std::string(2000,'d')+".emberreplay";
            Queue queue;
            CHECK(queue.Add({"C:\\dl\\notes.zip",unc,extended,tooLong})==0&&queue.Waiting()==0&&queue.Batches()==1&&queue.Finished()==0);
            CHECK(queue.Add({"C:\\dl\\more.txt"})==0&&queue.Batches()==1);                // still the same unreported batch
            const auto alone=queue.TakeSkipped();
            CHECK(alone&&alone->files==0&&alone->skipped==5&&queue.Finished()==1&&!queue.TakeSkipped());
            CHECK(queue.Add({"C:\\dl\\a.emberreplay","C:\\dl\\b.zip"})==1&&queue.Batches()==2);
            CHECK(queue.Add({unc})==0&&queue.Batches()==2&&!queue.TakeSkipped());          // joins the batch under way
            queue.Next();
            const auto batch=queue.Answered(1);
            CHECK(batch&&batch->files==1&&batch->skipped==2&&batch->held==1);
            std::vector<std::string> many;
            for(int i=0;i<70;++i)many.push_back("C:\\dl\\"+std::to_string(i)+".emberreplay");
            Queue full;
            CHECK(full.Add(many)==sf4e::replay_import::kMostWaiting&&full.Waiting()==sf4e::replay_import::kMostWaiting);
            CHECK(full.Add({"C:\\dl\\late.emberreplay"})==0);
            std::size_t answered=0;
            std::optional<sf4e::replay_import::Batch> done;
            while(full.Next()){done=full.Answered(1);++answered;}
            CHECK(answered==sf4e::replay_import::kMostWaiting&&done&&done->skipped==70-sf4e::replay_import::kMostWaiting+1);
            // Step reports the skipped-only batch on a menu, not before.
            Queue stepped;
            stepped.Add({"C:\\dl\\x.zip"});
            const auto never=[](const std::string&){return std::size_t(1);};
            CHECK(!sf4e::replay_import::Step(stepped,false,true,never)&&stepped.Finished()==0);
            const auto said=sf4e::replay_import::Step(stepped,true,true,never);
            CHECK(said&&said->skipped==1&&stepped.Finished()==1);
        }
        // Files still waiting when the game closes are kept and come back at the next start; with none waiting
        // there is no note, and a second start finds nothing.
        {
            using sf4e::replay_import::Queue;
            const auto note=root/"pending-imports.txt";
            Queue before;
            before.Add({"C:\\dl\\a.emberreplay","D:\\x\\b.usf4replay"});
            CHECK(sf4e::replay_import::Keep(note,before.Pending())&&std::filesystem::exists(note));
            Queue after;
            CHECK(sf4e::replay_import::Restore(note,after)==2&&!std::filesystem::exists(note));
            CHECK(after.Pending()==before.Pending()&&after.Waiting()==2);
            CHECK(sf4e::replay_import::Restore(note,after)==0);
            CHECK(sf4e::replay_import::Keep(note,{})&&!std::filesystem::exists(note));
        }
        // The runtime's import step (Step), as TickReplays calls it: one file a tick, only on Ember's menus
        // with no room, files waiting otherwise, and the batch reported on the tick its last file is answered.
        {
            using sf4e::replay_import::Queue;
            using sf4e::replay_import::Step;
            Queue queue;
            std::vector<std::string> imported;
            const auto doImport=[&](const std::string& file){imported.push_back(file);return file.find("bad")!=std::string::npos?std::size_t(0):std::size_t(2);};
            CHECK(!Step(queue,true,true,doImport)&&imported.empty());                  // nothing waits
            CHECK(queue.Add({"C:\\dl\\a.emberreplay","C:\\dl\\bad.emberreplay","C:\\dl\\c.emberreplay"})==3);
            CHECK(!Step(queue,false,true,doImport)&&!Step(queue,true,false,doImport)&&!Step(queue,false,false,doImport));
            CHECK(imported.empty()&&queue.Waiting()==3);                              // in a room or a match they wait
            CHECK(!Step(queue,true,true,doImport)&&imported.size()==1&&queue.Waiting()==2);   // one file a tick
            CHECK(!Step(queue,true,true,doImport)&&imported.size()==2);
            CHECK(!Step(queue,true,false,doImport)&&queue.Waiting()==1);                // a room joined mid-batch holds the rest
            const auto batch=Step(queue,true,true,doImport);
            CHECK(batch&&batch->files==3&&batch->failed==1&&batch->held==4&&imported.size()==3&&imported[1]=="C:\\dl\\bad.emberreplay");
            CHECK(queue.Waiting()==0&&queue.Batches()==1&&queue.Finished()==1);
            // A one-file batch begins and ends in one tick: both counts have moved by the time anyone looks.
            CHECK(queue.Add({"C:\\dl\\d.emberreplay"})==1&&queue.Batches()==2&&queue.Finished()==1);
            const auto single=Step(queue,true,true,doImport);
            CHECK(single&&single->files==1&&single->failed==0&&single->held==2&&queue.Batches()==2&&queue.Finished()==2);
        }
    }
    RemoveTempRoot(root);
    std::cout<<"Bounded readable diagnostics, unavailable state and worker export passed\n";
}
