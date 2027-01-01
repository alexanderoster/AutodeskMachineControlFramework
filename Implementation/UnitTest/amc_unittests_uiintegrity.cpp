/*++

Copyright (C) 2022 Autodesk Inc.

All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:
	* Redistributions of source code must retain the above copyright
	  notice, this list of conditions and the following disclaimer.
	* Redistributions in binary form must reproduce the above copyright
	  notice, this list of conditions and the following disclaimer in the
	  documentation and/or other materials provided with the distribution.
	* Neither the name of the Autodesk Inc. nor the
	  names of its contributors may be used to endorse or promote products
	  derived from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL AUTODESK INC. BE LIABLE FOR ANY
DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

*/

#include "amc_unittests_uifixture.hpp"
#include "amc_unittests_environmentfixture.hpp"
#include "amc_unittests_manualclock.hpp"
#include "amc_unittests_scriptedmachine.hpp"
#include "amc_statesignal.hpp"
#include "amc_toolpathhandler.hpp"
#include "libmcenv_signalhandler.hpp"
#include "common_importstream_native.hpp"

namespace AMCUnitTest {
namespace {
	const JSON& customPage(const JSON& doc)
	{
		return entry(doc, "custompages");
	}

	const JSON& customModule(const JSON& doc)
	{
		return entry(customPage(doc), "modules");
	}

	const JSON& widget(const JSON& doc, unsigned index = 0)
	{
		return item(rootModule(doc, index));
	}

	const JSON& eventParameter(const JSON& doc, unsigned index = 0)
	{
		return entry(attrs(child(customModule(doc))), "parameters", index);
	}

	struct CPanel : CSystemFixture, CUIContext {
		std::shared_ptr<CManualClock> timer;
		explicit CPanel(std::shared_ptr<CManualClock> source = std::make_shared<CManualClock>())
			: CSystemFixture(source), CUIContext(system->uiHandler()), timer(source) {}

		void package()
		{
			AMCCommon::CImportStream_Native stream(AMC_TEST_APIDOCS_PACKAGE);
			resources = AMC::CResourcePackage::makeFromStream(&stream, "images", "http://schemas.autodesk.com/amc/resourcepackage/2020/07");
		}

		std::string variables()
		{
			return R"(<sessionvariables><parameter name="label" type="string" default="initial"/>
				<parameter name="active" type="bool" default="1"/>
				<parameter name="build" type="uuid" default="00000000-0000-0000-0000-000000000000"/></sessionvariables>)";
		}

		void part(const std::string& options = "")
		{
			configure(R"(<partlist name="parts" )" + options + "/>", variables());
		}

		void image(const std::string& options)
		{
			configure(R"(<image name="picture" )" + options + "/>", variables());
		}

		void graph(const std::string& nodes = "")
		{
			configure(R"(<statemachinegraph name="graph" statemachine="station">)" + nodes + "</statemachinegraph>");
		}

		void logs(const std::string& options = "")
		{
			configure(R"(<logs name="history" )" + options + "/>");
		}

		void custom(const std::string& contents = "", const std::string& options = "")
		{
			configure("", R"(<custompage name="panel" component="JobPanel" )" + options + ">" + contents +
				"</custompage>" + variables());
		}

		void properties(const std::string& xml)
		{
			custom("<properties>" + xml + "</properties>");
		}

		void events(const std::string& xml)
		{
			custom("<events>" + xml + "</events>");
		}

		void submit(const std::string& parameters)
		{
			events(R"(<event name="submit">)" + parameters + "</event>");
		}

		void buttons(const std::string& children, const std::string& options = "")
		{
			configure(R"(<buttongroup name="actions" )" + options + ">" + children + "</buttongroup>", variables());
		}

		AMC::PParameterGroup group(const std::string& path)
		{
			return auth->getLegacyParameterHandler(true)->findGroup(path, true);
		}

		std::string selected()
		{
			return group("home.parts")->getParameterValueByName("selecteduuid");
		}

		rapidjson::Document invoke(const std::string& name, const std::string& sender, const std::string& payload = "")
		{
			auto response = ui->handleEvent(name, sender, payload, "", auth);
			if (response.getErrorCode())
				throw std::runtime_error(response.getErrorMessage());
			return parseJSON(response.getReturnValueJSON());
		}

		std::string payload(const std::string& fieldID, const std::string& value)
		{
			AMC::CJSONWriter writer;
			writer.addString(fieldID, value);
			return writer.saveToString();
		}

		rapidjson::Document selectPart(const std::string& id, const std::string& name = "inspect")
		{
			auto doc = render();
			auto& list = widget(doc);
			auto fieldID = str(attrs(list), "selectionvalueuuid");
			return invoke(name, str(list, "uuid"), payload(fieldID, id));
		}

		rapidjson::Document postValue(const std::string& value)
		{
			auto doc = render();
			return invoke("submit", str(child(customModule(doc)), "uuid"), payload(str(eventParameter(doc), "uuid"), value));
		}

		AMC::CUIFrontendSnapshot snapshot()
		{
			AMC::CUIFrontendSnapshot result;
			auto doc = render();
			result.readFromFrontendJSON(doc);
			return result;
		}

		void state(const std::string& name)
		{
			system->stateMachineData()->setInstanceStateName("station", name);
		}
	};

	struct CStationUI : CPanel {
		CStateMachineFixture station{*this, "station"};

		CStationUI()
		{
			auto registry = system->getStateSignalHandlerInstance();
			registry->registerInstance("station")->addSignalDefinition("process", {{"part", "uuid", false}}, {}, 100, 50, 3, nullptr);
			station.initialize();
			configure(R"(<partlist name="parts" sync:builduuid="session.build" selectevent="processpart"/>
				<statemachinegraph name="graph" statemachine="station"><node state="idle" x="1" y="2"/>
				<node state="run" x="3" y="4"/></statemachinegraph>)", variables());
		}

		// The part version provider looks up the job's stream. No geometry needs to be decoded.
		std::string bindJob()
		{
			auto login = model->CreateLoginHandler();
			auto user = login->CreateUser("tester", "operator", std::string(64, 'a'), std::string(64, 'b'), "Test User");
			auto stream = Utils::createUUID();
			auto job = Utils::createUUID();
			const uint64_t stamp = 1700000000000000ULL;
			model->CreateStorage()->StoreNewStream(stream, "part.3mf", "application/3mf", Bytes{1, 2}, user, stamp);
			model->CreateBuildJobHandler()->CreateJob(job, "Fixture", user, stream, stamp);
			auth->getFrontendState()->setSessionVariableAsUUID("build", job);
			return stream;
		}

		std::string process()
		{
			std::string received;
			timer->advanceMicroseconds(1000);
			station.step([&](auto& env) {
				auto request = own(env.ClaimSignalFromQueue("process"));
				if (!request)
					throw std::runtime_error("Missing process signal");
				received = request->GetUUID("part");
				request->SignalHandled();
				env.SetNextState("run");
			});
			if (!logger->critical.empty())
				throw std::runtime_error(logger->critical.front());
			return received;
		}
	};
}

	class CUIPartListTests : public CBehaviorTests {
	public:
		std::string getTestGroupName() override { return "UIPartList"; }

		void registerTests() override
		{
			const auto mandatory = eUnitTestCategory::utMandatoryPass;
			registerTest("BuildReset", "Reset the selection when the displayed build changes", mandatory, [this]() {
				CPanel f;
				f.part(R"(sync:builduuid="session.build" selectevent="inspect")");
				f.auth->getFrontendState()->setSessionVariableAsUUID("build", Utils::createUUID());
				f.selectPart(Utils::createUUID());
				f.auth->getFrontendState()->setSessionVariableAsUUID("build", Utils::createUUID());
				f.render();
				assertTrue(f.selected() == Utils::createEmptyUUID());
			});
			registerTest("EmptyBuild", "Start without a build", mandatory, [this]() {
				CPanel f;
				f.part();
				auto doc = f.render();
				auto& a = attrs(widget(doc));
				assertTrue(str(a, "builduuid") == Utils::createEmptyUUID());
			});
			registerTest("FixedBuild", "Preserve a configured build reference", mandatory, [this]() {
				CPanel f;
				f.part(R"(builduuid="11111111-2222-3333-4444-555555555555")");
				auto doc = f.render();
				auto& a = attrs(widget(doc));
				assertTrue(str(a, "builduuid") == "11111111-2222-3333-4444-555555555555");
			});
			registerTest("MissingJob", "Handle a build absent from storage", mandatory, [this]() {
				CPanel f;
				f.part(R"(builduuid="11111111-2222-3333-4444-555555555555")");
				auto doc = f.render();
				auto& a = attrs(widget(doc));
				assertTrue(member(a, "partstateversion") == 0);
			});
			registerTest("Loading", "Explain the pending state", mandatory, [this]() {
				CPanel f;
				f.part();
				auto doc = f.render();
				auto& a = attrs(widget(doc));
				assertTrue(str(a, "loadingtext") == "Loading build details...");
			});
			registerTest("CustomText", "Use the configured loading hint", mandatory, [this]() {
				CPanel f;
				f.part(R"(loadingtext="Reading parts")");
				auto doc = f.render();
				auto& a = attrs(widget(doc));
				assertTrue(str(a, "loadingtext") == "Reading parts");
			});
			registerTest("Details", "Show details by default", mandatory, [this]() {
				CPanel f;
				f.part();
				auto doc = f.render();
				auto& a = attrs(widget(doc));
				assertTrue(member(a, "showdetails") == true);
			});
			registerTest("Compact", "Allow compact lists", mandatory, [this]() {
				CPanel f;
				f.part(R"(showdetails="false" selectevent="inspect")");
				auto doc = f.render();
				auto& a = attrs(widget(doc));
				assertTrue(member(a, "showdetails") == false && str(a, "selectevent") == "inspect");
			});
			registerTest("Passive", "Allow a read only list", mandatory, [this]() {
				CPanel f;
				f.part();
				auto doc = f.render();
				auto& a = attrs(widget(doc));
				assertTrue(str(a, "selectevent").empty());
			});
			registerTest("FieldIdentity", "Separate the selection field from the widget", mandatory, [this]() {
				CPanel f;
				f.part();
				auto doc = f.render();
				auto& a = attrs(widget(doc));
				assertTrue(Utils::stringIsNonEmptyUUIDString(str(a, "selectionvalueuuid")) && str(a, "selectionvalueuuid") != str(widget(doc), "uuid"));
			});
			registerTest("EventName", "Validate selection event syntax", mandatory, [this]() {
				CPanel f;
				expectError(LIBMC_ERROR_INVALIDEVENTNAME, [&]() { f.part(R"(selectevent="bad name")"); });
			});
			registerTest("Select", "Store a selection posted through the UI", mandatory, [this]() {
				CPanel f;
				f.part(R"(selectevent="inspect")");
				auto id = Utils::createUUID();
				f.selectPart(id);
				assertTrue(f.selected() == id);
			});
			registerTest("Normalize", "Normalize the selected UUID", mandatory, [this]() {
				CPanel f;
				f.part();
				f.selectPart("AAAAAAAA-AAAA-AAAA-AAAA-AAAAAAAAAAAA");
				assertTrue(f.selected() == "aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa");
			});
			registerTest("Deselect", "Clear a selected part", mandatory, [this]() {
				CPanel f;
				f.part();
				f.selectPart(Utils::createUUID());
				f.selectPart(Utils::createEmptyUUID());
				assertTrue(f.selected() == Utils::createEmptyUUID());
			});
			registerTest("Sender", "Resolve the selection sender", mandatory, [this]() {
				CPanel f;
				f.part();
				assertTrue(str(f.selectPart(Utils::createUUID()), "sender") == "home.parts");
			});
			registerTest("FieldSender", "Resolve the selection field as a sender", mandatory, [this]() {
				CPanel f;
				f.part();
				auto fieldID = str(attrs(widget(f.render())), "selectionvalueuuid");
				assertTrue(str(f.invoke("inspect", fieldID), "sender") == "home.parts");
			});
			registerTest("Unrelated", "Ignore an unrelated payload field", mandatory, [this]() {
				CPanel f;
				f.part();
				auto id = Utils::createUUID();
				f.selectPart(id);
				f.invoke("inspect", str(widget(f.render()), "uuid"), f.payload(Utils::createUUID(), Utils::createUUID()));
				assertTrue(f.selected() == id);
			});
			registerTest("InvalidSelection", "Keep a valid selection after bad input", mandatory, [this]() {
				CPanel f;
				f.part();
				auto id = Utils::createUUID();
				f.selectPart(id);
				auto doc = f.render();
				auto body = f.payload(str(attrs(widget(doc)), "selectionvalueuuid"), "invalid");
				auto result = f.ui->handleEvent("inspect", str(widget(doc), "uuid"), body, "", f.auth);
				assertTrue(result.getErrorCode() != 0 && f.selected() == id);
			});
			registerTest("SameBuild", "Retain selection on repeated polls", mandatory, [this]() {
				CPanel f;
				f.part(R"(sync:builduuid="session.build")");
				f.auth->getFrontendState()->setSessionVariableAsUUID("build", Utils::createUUID());
				auto id = Utils::createUUID();
				f.selectPart(id);
				f.render();
				assertTrue(f.selected() == id);
			});
			registerTest("SessionDetails", "Refresh a session bound display setting", mandatory, [this]() {
				CPanel f;
				f.part(R"(sync:showdetails="session.active")");
				auto first = f.render();
				f.auth->getFrontendState()->setSessionVariableAsBool("active", false);
				assertTrue(member(attrs(widget(first)), "showdetails") == true && member(attrs(widget(f.render())), "showdetails") == false);
			});
		}
	};

	class CUIImageTests : public CBehaviorTests {
	public:
		std::string getTestGroupName() override { return "UIImage"; }

		void registerTests() override
		{
			const auto mandatory = eUnitTestCategory::utMandatoryPass;
			registerTest("Packaged", "Resolve an image by package name", mandatory, [this]() {
				CPanel f;
				f.package();
				f.image(R"(resource="favicon.png")");
				auto doc = f.render();
				auto& a = attrs(widget(doc));
				assertTrue(str(a, "resource") == f.resources->findEntryByName("favicon.png", true)->getUUID());
			});
			registerTest("Direct", "Normalize an explicit image ID", mandatory, [this]() {
				CPanel f;
				f.image(R"(resource="AAAAAAAA-AAAA-AAAA-AAAA-AAAAAAAAAAAA")");
				auto doc = f.render();
				auto& a = attrs(widget(doc));
				assertTrue(str(a, "resource") == "aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa");
			});
			registerTest("Unknown", "Render a missing resource safely", mandatory, [this]() {
				CPanel f;
				f.image(R"(resource="absent")");
				auto doc = f.render();
				auto& a = attrs(widget(doc));
				assertTrue(str(a, "resource") == Utils::createEmptyUUID());
			});
			registerTest("NoDark", "Keep the optional dark image unset", mandatory, [this]() {
				CPanel f;
				f.image(R"(resource="11111111-2222-3333-4444-555555555555")");
				auto doc = f.render();
				auto& a = attrs(widget(doc));
				assertTrue(str(a, "dark_resource") == Utils::createEmptyUUID());
			});
			registerTest("DarkPackage", "Resolve the dark resource independently", mandatory, [this]() {
				CPanel f;
				f.package();
				f.image(R"(resource="absent" dark_resource="favicon.png")");
				auto doc = f.render();
				auto& a = attrs(widget(doc));
				assertTrue(str(a, "resource") == Utils::createEmptyUUID() && str(a, "dark_resource") == f.resources->findEntryByName("favicon.png", true)->getUUID());
			});
			registerTest("Alternates", "Preserve distinct light and dark resources", mandatory, [this]() {
				CPanel f;
				f.image(R"(resource="11111111-2222-3333-4444-555555555555" dark_resource="bbbbbbbb-bbbb-bbbb-bbbb-bbbbbbbbbbbb")");
				auto doc = f.render();
				auto& a = attrs(widget(doc));
				assertTrue(str(a, "dark_resource") == "bbbbbbbb-bbbb-bbbb-bbbb-bbbbbbbbbbbb" && str(a, "resource") != str(a, "dark_resource"));
			});
			registerTest("NaturalSize", "Omit unspecified dimensions", mandatory, [this]() {
				CPanel f;
				f.image(R"(resource="logo")");
				auto doc = f.render();
				auto& a = attrs(widget(doc));
				assertTrue(!a.HasMember("aspectratio") && !a.HasMember("maxwidth") && !a.HasMember("maxheight"));
			});
			registerTest("Bounds", "Keep independent width and height limits", mandatory, [this]() {
				CPanel f;
				f.image(R"(resource="logo" maxwidth="480" maxheight="240")");
				auto doc = f.render();
				auto& a = attrs(widget(doc));
				assertTrue(str(a, "maxwidth") == "480" && str(a, "maxheight") == "240");
			});
			registerTest("Ratio", "Preserve a fractional aspect ratio", mandatory, [this]() {
				CPanel f;
				f.image(R"(resource="logo" aspectratio="1.25")");
				auto doc = f.render();
				auto& a = attrs(widget(doc));
				assertTrue(str(a, "aspectratio") == "1.25" && !a.HasMember("maxheight"));
			});
			registerTest("EmptyWidth", "Treat an empty width as unspecified", mandatory, [this]() {
				CPanel f;
				f.image(R"(resource="logo" maxwidth="" maxheight="64")");
				auto doc = f.render();
				auto& a = attrs(widget(doc));
				assertTrue(!a.HasMember("maxwidth") && str(a, "maxheight") == "64");
			});
			registerTest("Required", "Require a resource declaration", mandatory, [this]() {
				CPanel f;
				expectError(LIBMC_ERROR_EXPRESSIONVALUEMISSING, [&]() { f.image(""); });
			});
			registerTest("Conflicting", "Reject competing image sources", mandatory, [this]() {
				CPanel f;
				expectError(LIBMC_ERROR_EXPRESSIONVALUEGIVENTWICE, [&]() { f.image(R"(resource="a" sync:resource="session.label")"); });
			});
			registerTest("SessionResource", "Resolve a session image", mandatory, [this]() {
				CPanel f;
				auto id = Utils::createUUID();
				f.image(R"(sync:resource="session.label")");
				f.auth->getFrontendState()->setSessionVariable("label", id);
				assertTrue(str(attrs(widget(f.render())), "resource") == id);
			});
			registerTest("SessionDark", "Refresh only the dark variant", mandatory, [this]() {
				CPanel f;
				f.package();
				f.image(R"(resource="absent" sync:dark_resource="session.label")");
				f.render();
				f.auth->getFrontendState()->setSessionVariable("label", "favicon.png");
				auto doc = f.render();
				assertTrue(str(attrs(widget(doc)), "dark_resource") == f.resources->findEntryByName("favicon.png", true)->getUUID());
			});
			registerTest("SessionBounds", "Recompute a session width", mandatory, [this]() {
				CPanel f;
				f.image(R"(resource="logo" sync:maxwidth="session.label" maxheight="72")");
				f.auth->getFrontendState()->setSessionVariable("label", "160");
				f.render();
				f.auth->getFrontendState()->setSessionVariable("label", "320");
				auto doc = f.render();
				assertTrue(str(attrs(widget(doc)), "maxwidth") == "320" && str(attrs(widget(doc)), "maxheight") == "72");
			});
			registerTest("ClearRatio", "Remove a cleared sizing hint", mandatory, [this]() {
				CPanel f;
				f.image(R"(resource="logo" sync:aspectratio="session.label")");
				f.auth->getFrontendState()->setSessionVariable("label", "2");
				auto first = f.render();
				f.auth->getFrontendState()->setSessionVariable("label", "");
				assertTrue(str(attrs(widget(first)), "aspectratio") == "2" && !attrs(widget(f.render())).HasMember("aspectratio"));
			});
			registerTest("Isolation", "Separate image caches by session", mandatory, [this]() {
				CPanel f;
				f.image(R"(sync:resource="session.label")");
				auto first = f.auth;
				auto a = Utils::createUUID(), b = Utils::createUUID();
				first->getFrontendState()->setSessionVariable("label", a);
				f.render();
				f.auth = f.session();
				f.auth->getFrontendState()->setSessionVariable("label", b);
				assertTrue(str(attrs(widget(f.render())), "resource") == b);
				f.auth = first;
				assertTrue(str(attrs(widget(f.render())), "resource") == a);
			});
			registerTest("Sender", "Resolve a picture as an event sender", mandatory, [this]() {
				CPanel f;
				f.image(R"(resource="logo")");
				auto doc = f.invoke("inspect", str(widget(f.render()), "uuid"));
				assertTrue(str(doc, "sender") == "home.picture");
			});
		}
	};

	class CUIStateMachineGraphTests : public CBehaviorTests {
	public:
		std::string getTestGroupName() override { return "UIStateMachineGraph"; }

		void registerTests() override
		{
			const auto mandatory = eUnitTestCategory::utMandatoryPass;
			registerTest("Machine", "Expose the graph target", mandatory, [this]() {
				CPanel f;
				f.graph();
				auto doc = f.render();
				auto& a = attrs(widget(doc));
				assertTrue(str(a, "statemachine") == "station");
			});
			registerTest("Inactive", "Show no state before startup", mandatory, [this]() {
				CPanel f;
				f.graph();
				auto doc = f.render();
				auto& a = attrs(widget(doc));
				assertTrue(str(a, "activestate").empty());
			});
			registerTest("AutoLayout", "Allow automatic layout", mandatory, [this]() {
				CPanel f;
				f.graph();
				auto doc = f.render();
				auto& a = attrs(widget(doc));
				assertTrue(!a.HasMember("nodepositions"));
			});
			registerTest("Position", "Serialize a fixed position", mandatory, [this]() {
				CPanel f;
				f.graph(R"(<node state="idle" x="10" y="25"/>)");
				auto doc = f.render();
				auto& a = attrs(widget(doc));
				assertTrue(str(a, "nodepositions") == "idle:10:25");
			});
			registerTest("Multiple", "Preserve node order", mandatory, [this]() {
				CPanel f;
				f.graph(R"(<node state="run" x="2" y="1"/><node state="idle" x="4" y="3"/>)");
				auto doc = f.render();
				auto& a = attrs(widget(doc));
				assertTrue(str(a, "nodepositions") == "run:2:1;idle:4:3");
			});
			registerTest("Fraction", "Preserve fractional coordinates", mandatory, [this]() {
				CPanel f;
				f.graph(R"(<node state="run" x="0.5" y="2.75"/>)");
				auto doc = f.render();
				auto& a = attrs(widget(doc));
				assertTrue(str(a, "nodepositions") == "run:0.5:2.75");
			});
			registerTest("MissingX", "Leave the horizontal position open", mandatory, [this]() {
				CPanel f;
				f.graph(R"(<node state="idle" y="7"/>)");
				auto doc = f.render();
				auto& a = attrs(widget(doc));
				assertTrue(str(a, "nodepositions") == "idle:-1:7");
			});
			registerTest("MissingY", "Leave the vertical position open", mandatory, [this]() {
				CPanel f;
				f.graph(R"(<node state="idle" x="6"/>)");
				auto doc = f.render();
				auto& a = attrs(widget(doc));
				assertTrue(str(a, "nodepositions") == "idle:6:-1");
			});
			registerTest("InvalidPosition", "Fall back on unreadable coordinates", mandatory, [this]() {
				CPanel f;
				f.graph(R"(<node state="run" x="bad" y="0"/>)");
				auto doc = f.render();
				auto& a = attrs(widget(doc));
				assertTrue(str(a, "nodepositions") == "run:-1:0");
			});
			registerTest("Unnamed", "Skip a node without a state attribute", mandatory, [this]() {
				CPanel f;
				f.graph(R"(<node x="1"/><node state="idle"/>)");
				auto doc = f.render();
				auto& a = attrs(widget(doc));
				assertTrue(str(a, "nodepositions") == "idle:-1:-1");
			});
			registerTest("Metadata", "Ignore unrelated graph children", mandatory, [this]() {
				CPanel f;
				f.graph(R"(<note state="idle" x="2"/>)");
				auto doc = f.render();
				auto& a = attrs(widget(doc));
				assertTrue(!a.HasMember("nodepositions"));
			});
			registerTest("Origin", "Keep the coordinate origin", mandatory, [this]() {
				CPanel f;
				f.graph(R"(<node state="run" x="0" y="0"/>)");
				auto doc = f.render();
				auto& a = attrs(widget(doc));
				assertTrue(str(a, "nodepositions") == "run:0:0");
			});
			registerTest("RequiredMachine", "Require a machine attribute", mandatory, [this]() {
				CPanel f;
				expectError(LIBMC_ERROR_INVALIDPARAM, [&]() { f.configure(R"(<statemachinegraph name="g"/>)"); });
			});
			registerTest("Startup", "Observe a machine registered after the graph", mandatory, [this]() {
				CPanel f;
				f.graph();
				auto first = f.render();
				f.state("idle");
				assertTrue(str(attrs(widget(first)), "activestate").empty() && str(attrs(widget(f.render())), "activestate") == "idle");
			});
			registerTest("Transition", "Update only the active state", mandatory, [this]() {
				CPanel f;
				f.graph();
				f.state("idle");
				auto before = f.render();
				f.state("run");
				auto after = f.render();
				assertTrue(str(widget(before), "uuid") == str(widget(after), "uuid") && str(attrs(widget(after)), "activestate") == "run");
			});
			registerTest("Stop", "Clear the state after shutdown", mandatory, [this]() {
				CPanel f;
				f.graph();
				f.state("run");
				f.render();
				f.state("");
				assertTrue(str(attrs(widget(f.render())), "activestate").empty());
			});
			registerTest("Isolation", "Read only the configured machine", mandatory, [this]() {
				CPanel f;
				f.graph();
				f.state("idle");
				f.system->stateMachineData()->setInstanceStateName("other", "failed");
				assertTrue(str(attrs(widget(f.render())), "activestate") == "idle");
			});
			registerTest("StableState", "Avoid redundant graph updates", mandatory, [this]() {
				CPanel f;
				f.graph();
				f.state("idle");
				auto before = f.snapshot();
				f.state("idle");
				assertTrue(before.equals(f.snapshot()));
			});
			registerTest("Patch", "Limit a transition to one changed attribute", mandatory, [this]() {
				CPanel f;
				f.graph(R"(<node state="idle"/>)");
				auto id = str(widget(f.render()), "uuid");
				f.state("idle");
				auto before = f.snapshot();
				f.state("run");
				auto patch = AMC::CUIFrontendPatch::createDiff(before, f.snapshot());
				assertTrue(patch.getChanges().at(id).size() == 1 && patch.getChanges().at(id).count("activestate") == 1);
			});
			registerTest("Sender", "Resolve a graph event sender", mandatory, [this]() {
				CPanel f;
				f.graph();
				auto result = f.invoke("inspect", str(widget(f.render()), "uuid"));
				assertTrue(str(result, "sender") == "home.graph");
			});
		}
	};

	class CUILogsTests : public CBehaviorTests {
	public:
		std::string getTestGroupName() override { return "UILogs"; }

		void registerTests() override
		{
			const auto mandatory = eUnitTestCategory::utMandatoryPass;
			registerTest("DefaultCount", "Start with the standard log window", mandatory, [this]() {
				CPanel f;
				f.logs();
				auto doc = f.render();
				auto& a = attrs(rootModule(doc));
				assertTrue(member(a, "defaultcount") == 200);
			});
			registerTest("DefaultLimit", "Set the default client retention limit", mandatory, [this]() {
				CPanel f;
				f.logs();
				auto doc = f.render();
				auto& a = attrs(rootModule(doc));
				assertTrue(member(a, "maxcliententries") == 2000);
			});
			registerTest("DefaultToolbar", "Show the toolbar by default", mandatory, [this]() {
				CPanel f;
				f.logs();
				auto doc = f.render();
				auto& a = attrs(rootModule(doc));
				assertTrue(member(a, "showtoolbar") == true);
			});
			registerTest("DownloadName", "Set a fallback download prefix", mandatory, [this]() {
				CPanel f;
				f.logs();
				auto doc = f.render();
				auto& a = attrs(rootModule(doc));
				assertTrue(str(a, "downloadprefix") == "log");
			});
			registerTest("Caption", "Preserve escaped caption text", mandatory, [this]() {
				CPanel f;
				f.logs(R"(caption="Heat &amp; flow")");
				auto doc = f.render();
				auto& a = attrs(rootModule(doc));
				assertTrue(str(a, "caption") == "Heat & flow");
			});
			registerTest("Window", "Separate initial and retained counts", mandatory, [this]() {
				CPanel f;
				f.logs(R"(defaultcount="20" maxcliententries="800")");
				auto doc = f.render();
				auto& a = attrs(rootModule(doc));
				assertTrue(member(a, "defaultcount") == 20 && member(a, "maxcliententries") == 800);
			});
			registerTest("NoToolbar", "Honor a hidden toolbar", mandatory, [this]() {
				CPanel f;
				f.logs(R"(showtoolbar="false")");
				auto doc = f.render();
				auto& a = attrs(rootModule(doc));
				assertTrue(member(a, "showtoolbar") == false && member(a, "visible") == true);
			});
			registerTest("CustomPrefix", "Use the configured export prefix", mandatory, [this]() {
				CPanel f;
				f.logs(R"(downloadprefix="station_2")");
				auto doc = f.render();
				auto& a = attrs(rootModule(doc));
				assertTrue(str(a, "downloadprefix") == "station_2");
			});
			registerTest("CountFallback", "Recover from a nonnumeric window", mandatory, [this]() {
				CPanel f;
				f.logs(R"(defaultcount="many")");
				auto doc = f.render();
				auto& a = attrs(rootModule(doc));
				assertTrue(member(a, "defaultcount") == 200);
			});
			registerTest("LimitFallback", "Recover from a nonnumeric limit", mandatory, [this]() {
				CPanel f;
				f.logs(R"(defaultcount="12" maxcliententries="800extra")");
				auto doc = f.render();
				auto& a = attrs(rootModule(doc));
				assertTrue(member(a, "maxcliententries") == 2000 && member(a, "defaultcount") == 12);
			});
			registerTest("ZeroWindow", "Respect a zero initial count", mandatory, [this]() {
				CPanel f;
				f.logs(R"(defaultcount="0")");
				auto doc = f.render();
				auto& a = attrs(rootModule(doc));
				assertTrue(member(a, "defaultcount") == 0);
			});
			registerTest("Identity", "Identify a log module in the frontend", mandatory, [this]() {
				CPanel f;
				f.logs(R"(caption="History")");
				auto doc = f.render();
				auto& a = attrs(rootModule(doc));
				assertTrue(str(rootModule(doc), "moduletype") == "logs" && str(a, "caption") == "History");
			});
			registerTest("TwoViewers", "Isolate settings between log panels", mandatory, [this]() {
				CPanel f;
				f.configure(R"(<logs name="one" downloadprefix="A"/><logs name="two" downloadprefix="B"/>)");
				auto doc = f.render();
				assertTrue(str(attrs(rootModule(doc)), "downloadprefix") == "A" && str(attrs(rootModule(doc, 1)), "downloadprefix") == "B");
				assertTrue(str(rootModule(doc), "uuid") != str(rootModule(doc, 1), "uuid"));
			});
			registerTest("Scope", "Hide log modules outside the active page", mandatory, [this]() {
				CPanel f;
				f.logs();
				std::set<std::string> empty;
				auto scoped = f.render(&empty);
				assertTrue(!entry(scoped, "pages").HasMember("modules") && str(rootModule(f.render()), "moduletype") == "logs");
			});
			registerTest("StableView", "Keep unchanged log settings stable", mandatory, [this]() {
				CPanel f;
				f.logs();
				auto first = f.snapshot();
				assertTrue(first.equals(f.snapshot()));
			});
		}
	};

	class CUICustomPagesTests : public CBehaviorTests {
	public:
		std::string getTestGroupName() override { return "UICustomPages"; }

		void registerTests() override
		{
			const auto mandatory = eUnitTestCategory::utMandatoryPass;
			registerTest("Duplicate", "Reject conflicting property names", mandatory, [this]() {
				CPanel f;
				expectError(LIBMC_ERROR_DUPLICATEFRONTENDATTRIBUTENAME, [&]() {
					f.properties(R"(<property name="mode" type="string" value="a"/><property name="mode" type="string" value="b"/>)");
				});
			});
			registerTest("Property", "Publish a custom property", mandatory, [this]() {
				CPanel f;
				f.properties(R"(<property name="mode" type="string" value="auto"/>)");
				assertTrue(str(attrs(customModule(f.render())), "mode") == "auto");
			});
			registerTest("NoPageName", "Require a custom page name", mandatory, [this]() {
				CPanel f;
				expectError(LIBMC_ERROR_MISSINGPAGENAME, [&]() {
					f.configure("", R"(<custompage component="JobPanel"/>)");
				});
			});
			registerTest("BadPageName", "Reject a malformed page name", mandatory, [this]() {
				CPanel f;
				expectError(LIBMC_ERROR_INVALIDMODULENAME, [&]() {
					f.configure("", R"(<custompage name="bad name" component="JobPanel"/>)");
				});
			});
			registerTest("NoComponent", "Require the component declaration", mandatory, [this]() {
				CPanel f;
				expectError(LIBMC_ERROR_MISSINGCOMPONENTNAME, [&]() {
					f.configure("", R"(<custompage name="panel"/>)");
				});
			});
			registerTest("EmptyComponent", "Reject an empty component", mandatory, [this]() {
				CPanel f;
				expectError(LIBMC_ERROR_INVALIDCOMPONENTNAME, [&]() {
					f.configure("", R"(<custompage name="panel" component=""/>)");
				});
			});
			registerTest("PageCollision", "Protect standard page names", mandatory, [this]() {
				CPanel f;
				expectError(LIBMC_ERROR_DUPLICATEPAGE, [&]() {
					f.configure("", R"(<custompage name="home" component="Panel"/>)");
				});
			});
			registerTest("CustomCollision", "Reject duplicate custom pages", mandatory, [this]() {
				CPanel f;
				expectError(LIBMC_ERROR_DUPLICATEPAGE, [&]() {
					f.configure("", R"(<custompage name="panel" component="A"/><custompage name="panel" component="B"/>)");
				});
			});
			registerTest("NoPropertyName", "Require property names", mandatory, [this]() {
				CPanel f;
				expectError(LIBMC_ERROR_CUSTOMPAGEPROPERTYNAMEMISSING, [&]() {
					f.properties(R"(<property type="string" value="a"/>)");
				});
			});
			registerTest("NoPropertyType", "Require a property type", mandatory, [this]() {
				CPanel f;
				expectError(LIBMC_ERROR_CUSTOMPAGEPROPERTYTYPEMISSING, [&]() {
					f.properties(R"(<property name="mode" value="a"/>)");
				});
			});
			registerTest("ConflictingValue", "Reject ambiguous property values", mandatory, [this]() {
				CPanel f;
				expectError(LIBMC_ERROR_EXPRESSIONVALUEGIVENTWICE, [&]() {
					f.properties(R"(<property name="mode" type="string" value="a" sync:value="session.label"/>)");
				});
			});
			registerTest("Identity", "Resolve a custom component", mandatory, [this]() {
				CPanel f;
				f.custom();
				auto doc = f.render();
				auto& a = customPage(doc);
				assertTrue(str(a, "name") == "panel" && str(a, "component") == "JobPanel");
			});
			registerTest("Visible", "Show a custom page by default", mandatory, [this]() {
				CPanel f;
				f.custom();
				auto doc = f.render();
				auto& a = customPage(doc);
				assertTrue(member(a, "visible") == true);
			});
			registerTest("Hidden", "Respect an explicit hidden page", mandatory, [this]() {
				CPanel f;
				f.custom("", R"(visible="0")");
				auto doc = f.render();
				auto& a = customPage(doc);
				assertTrue(member(a, "visible") == false && str(a, "name") == "panel");
			});
			registerTest("Metadata", "Publish navigation metadata", mandatory, [this]() {
				CPanel f;
				f.custom("", R"(caption="Job" description="Review parts")");
				auto doc = f.render();
				auto& a = customPage(doc);
				assertTrue(str(a, "caption") == "Job" && str(a, "description") == "Review parts");
			});
			registerTest("Icon", "Preserve the configured icon", mandatory, [this]() {
				CPanel f;
				f.custom("", R"(icon="gear")");
				auto doc = f.render();
				auto& a = customPage(doc);
				assertTrue(str(a, "icon") == "gear");
			});
			registerTest("Separate", "Separate normal and custom pages", mandatory, [this]() {
				CPanel f;
				f.custom();
				auto doc = f.render();
				auto& a = customPage(doc);
				assertTrue(str(entry(doc, "pages"), "name") == "home" && str(a, "name") == "panel");
			});
			registerTest("ModuleType", "Publish the custom module wrapper", mandatory, [this]() {
				CPanel f;
				f.custom();
				auto doc = f.render();
				auto& a = customPage(doc);
				assertTrue(str(entry(a, "modules"), "moduletype") == "custom");
			});
			registerTest("ChildModule", "Include additional modules on the panel", mandatory, [this]() {
				CPanel f;
				f.custom(R"(<modules><logs name="history"/></modules>)");
				auto doc = f.render();
				auto& a = customPage(doc);
				assertTrue(str(entry(a, "modules", 1), "moduletype") == "logs");
			});
			registerTest("Properties", "Keep multiple property values distinct", mandatory, [this]() {
				CPanel f;
				f.properties(R"(<property name="title" type="string" value="Top"/><property name="detail" type="string" value="Bottom"/>)");
				auto doc = f.render();
				auto& a = attrs(customModule(doc));
				assertTrue(str(a, "title") == "Top" && str(a, "detail") == "Bottom");
			});
			registerTest("Escaped", "Decode XML property text once", mandatory, [this]() {
				CPanel f;
				f.properties(R"(<property name="title" type="string" value="A &amp; &quot;B&quot;"/>)");
				assertTrue(str(attrs(customModule(f.render())), "title") == "A & \"B\"");
			});
			registerTest("Legacy", "Expose fixed properties to the plugin", mandatory, [this]() {
				CPanel f;
				f.properties(R"(<property name="mode" type="string" value="manual"/>)");
				assertTrue(f.group("panel")->getParameterValueByName("mode") == "manual");
			});
			registerTest("Binding", "Refresh a synchronized property", mandatory, [this]() {
				CPanel f;
				f.properties(R"(<property name="title" type="string" sync:value="session.label"/>)");
				auto first = f.render();
				f.auth->getFrontendState()->setSessionVariable("label", "updated");
				assertTrue(str(attrs(customModule(first)), "title") == "initial" && str(attrs(customModule(f.render())), "title") == "updated");
			});
			registerTest("Inactive", "Skip modules on an inactive panel", mandatory, [this]() {
				CPanel f;
				f.custom();
				std::set<std::string> active{"home"};
				auto doc = f.render(&active);
				assertTrue(str(customPage(doc), "name") == "panel" && !customPage(doc).HasMember("modules"));
			});
			registerTest("Active", "Publish modules on the selected panel", mandatory, [this]() {
				CPanel f;
				f.custom();
				std::set<std::string> active{"panel"};
				auto doc = f.render(&active);
				assertTrue(customModule(doc).IsObject() && !entry(doc, "pages").HasMember("modules"));
			});
		}
	};

	class CUICustomEventsTests : public CBehaviorTests {
	public:
		std::string getTestGroupName() override { return "UICustomEvents"; }

		void registerTests() override
		{
			const auto mandatory = eUnitTestCategory::utMandatoryPass;
			registerTest("Bound", "Read a session default", mandatory, [this]() {
				CPanel f;
				f.submit(R"(<eventparameter name="value" sync:default="session.label"/>)");
				assertTrue(str(eventParameter(f.render()), "defaultvalue") == "initial");
			});
			registerTest("Duplicate", "Reject duplicate event parameters", mandatory, [this]() {
				CPanel f;
				expectError(LIBMC_ERROR_DUPLICATEPARAMETERNAME, [&]() {
					f.submit(R"(<eventparameter name="value"/><eventparameter name="value"/>)");
				});
			});
			registerTest("Dispatch", "Submit a custom value", mandatory, [this]() {
				CPanel f;
				f.submit(R"(<eventparameter name="value" default="yes"/>)");
				assertTrue(str(f.postValue("done"), "received") == "done");
			});
			registerTest("NoName", "Require an event name", mandatory, [this]() {
				CPanel f;
				expectError(LIBMC_ERROR_CUSTOMPAGEVENTNAMEMISSING, [&]() {
					f.events("<event/>");
				});
			});
			registerTest("EmptyName", "Reject a blank event name", mandatory, [this]() {
				CPanel f;
				expectError(LIBMC_ERROR_CUSTOMPAGEVENTNAMEMISSING, [&]() {
					f.events(R"(<event name=""/>)");
				});
			});
			registerTest("InvalidName", "Keep event names addressable", mandatory, [this]() {
				CPanel f;
				expectError(LIBMC_ERROR_INVALIDCUSTOMPAGEVENTNAME, [&]() {
					f.events(R"(<event name="bad/name"/>)");
				});
			});
			registerTest("EventCollision", "Prevent duplicate event declarations", mandatory, [this]() {
				CPanel f;
				expectError(LIBMC_ERROR_DUPLICATECUSTOMPAGEVENTNAME, [&]() {
					f.events(R"(<event name="submit"/><event name="submit"/>)");
				});
			});
			registerTest("UnnamedField", "Require a parameter name", mandatory, [this]() {
				CPanel f;
				expectError(LIBMC_ERROR_INVALIDEVENTPARAMETERNAME, [&]() {
					f.submit(R"(<eventparameter default="text"/>)");
				});
			});
			registerTest("ParameterPath", "Reject path syntax in field names", mandatory, [this]() {
				CPanel f;
				expectError(LIBMC_ERROR_INVALIDEVENTPARAMETERNAME, [&]() {
					f.submit(R"(<eventparameter name="job.value"/>)");
				});
			});
			registerTest("TwoDefaults", "Reject competing defaults", mandatory, [this]() {
				CPanel f;
				expectError(LIBMC_ERROR_EXPRESSIONVALUEGIVENTWICE, [&]() {
					f.submit(R"(<eventparameter name="value" default="a" sync:default="session.label"/>)");
				});
			});
			registerTest("EventName", "Expose an event to a custom client", mandatory, [this]() {
				CPanel f;
				f.submit("");
				auto doc = f.render();
				auto& e = child(customModule(doc));
				assertTrue(str(e, "moduletype") == "event" && str(attrs(e), "eventname") == "submit");
			});
			registerTest("NoParameters", "Represent a parameterless event", mandatory, [this]() {
				CPanel f;
				f.submit("");
				auto doc = f.render();
				assertTrue(field(attrs(child(customModule(doc))), "parameters", rapidjson::kArrayType).Empty());
			});
			registerTest("ParameterMetadata", "Describe a parameter and its default", mandatory, [this]() {
				CPanel f;
				f.submit(R"(<eventparameter name="value" default="ready"/>)");
				auto doc = f.render();
				assertTrue(str(eventParameter(doc), "name") == "value" && str(eventParameter(doc), "defaultvalue") == "ready");
			});
			registerTest("DistinctIDs", "Distinguish a parameter from its event", mandatory, [this]() {
				CPanel f;
				f.submit(R"(<eventparameter name="value"/>)");
				auto doc = f.render();
				auto id = str(eventParameter(doc), "uuid");
				assertTrue(Utils::stringIsNonEmptyUUIDString(id) && id != str(child(customModule(doc)), "uuid"));
			});
			registerTest("StableIDs", "Keep field identifiers across polls", mandatory, [this]() {
				CPanel f;
				f.submit(R"(<eventparameter name="value"/>)");
				auto id = str(eventParameter(f.render()), "uuid");
				assertTrue(str(eventParameter(f.render()), "uuid") == id);
			});
			registerTest("TwoFields", "Expose separate fields on one event", mandatory, [this]() {
				CPanel f;
				f.submit(R"(<eventparameter name="value"/><eventparameter name="part"/>)");
				auto doc = f.render();
				auto& a = eventParameter(doc);
				auto& b = eventParameter(doc, 1);
				assertTrue(str(a, "name") != str(b, "name") && str(a, "uuid") != str(b, "uuid"));
			});
			registerTest("TwoEvents", "Allow separate callbacks to use the same key", mandatory, [this]() {
				CPanel f;
				f.events(R"(<event name="inspect"><eventparameter name="value"/></event><event name="submit"><eventparameter name="value"/></event>)");
				auto doc = f.render();
				auto& other = entry(attrs(child(customModule(doc), 1)), "parameters");
				assertTrue(str(other, "uuid") != str(eventParameter(doc), "uuid"));
			});
			registerTest("Sender", "Resolve a custom event path", mandatory, [this]() {
				CPanel f;
				f.submit(R"(<eventparameter name="value"/>)");
				assertTrue(str(f.postValue("ok"), "sender") == "panel.submit");
			});
			registerTest("FieldSender", "Resolve a custom parameter path", mandatory, [this]() {
				CPanel f;
				f.submit(R"(<eventparameter name="value"/>)");
				auto id = str(eventParameter(f.render()), "uuid");
				assertTrue(str(f.invoke("inspect", id), "sender") == "panel.submit.value");
			});
			registerTest("RetainPosted", "Show the submitted value on the next poll", mandatory, [this]() {
				CPanel f;
				f.submit(R"(<eventparameter name="value" default="old"/>)");
				f.postValue("new");
				assertTrue(str(eventParameter(f.render()), "defaultvalue") == "new");
			});
			registerTest("QuotedText", "Round trip special characters through a callback", mandatory, [this]() {
				CPanel f;
				f.submit(R"(<eventparameter name="value"/>)");
				std::string value = "A\"B\nC";
				assertTrue(str(f.postValue(value), "received") == value);
			});
			registerTest("EmptyValue", "Clear a previous event value", mandatory, [this]() {
				CPanel f;
				f.submit(R"(<eventparameter name="value" default="old"/>)");
				assertTrue(str(f.postValue(""), "received").empty());
			});
			registerTest("Isolation", "Keep event data private to a session", mandatory, [this]() {
				CPanel f;
				f.submit(R"(<eventparameter name="value" default="initial"/>)");
				f.postValue("private");
				f.auth = f.session();
				assertTrue(str(eventParameter(f.render()), "defaultvalue") == "initial");
			});
			registerTest("Refresh", "Use the current session default on every render", mandatory, [this]() {
				CPanel f;
				f.submit(R"(<eventparameter name="value" sync:default="session.label"/>)");
				f.render();
				f.auth->getFrontendState()->setSessionVariable("label", "updated");
				assertTrue(str(eventParameter(f.render()), "defaultvalue") == "updated");
			});
			registerTest("Malformed", "Preserve values after a malformed post", mandatory, [this]() {
				CPanel f;
				f.submit(R"(<eventparameter name="value"/>)");
				f.postValue("keep");
				auto doc = f.render();
				auto body = R"({")" + str(eventParameter(doc), "uuid") + R"(":{}})";
				auto result = f.ui->handleEvent("submit", str(child(customModule(doc)), "uuid"), body, "", f.auth);
				assertTrue(result.getErrorCode() == LIBMC_ERROR_INVALIDEVENTPARAMETERS);
				assertTrue(str(eventParameter(f.render()), "defaultvalue") == "keep");
			});
		}
	};

	class CUIButtonGroupTests : public CBehaviorTests {
	public:
		std::string getTestGroupName() override { return "UIButtonGroup"; }

		void registerTests() override
		{
			const auto mandatory = eUnitTestCategory::utMandatoryPass;
			registerTest("Default", "Align actions to the right by default", mandatory, [this]() {
				CPanel f;
				f.buttons("<button/><button/>");
				assertTrue(str(attrs(widget(f.render())), "buttondistribution") == "rightaligned");
			});
			registerTest("Left", "Respect left alignment", mandatory, [this]() {
				CPanel f;
				f.buttons("<button/><button/>", R"(distribution="leftaligned")");
				assertTrue(str(attrs(widget(f.render())), "buttondistribution") == "leftaligned");
			});
			registerTest("Centered", "Center a row of actions", mandatory, [this]() {
				CPanel f;
				f.buttons("<button/><button/>", R"(distribution="centered")");
				assertTrue(str(attrs(widget(f.render())), "buttondistribution") == "centered");
			});
			registerTest("Equal", "Share space equally", mandatory, [this]() {
				CPanel f;
				f.buttons("<button/><button/>", R"(distribution="equal")");
				assertTrue(str(attrs(widget(f.render())), "buttondistribution") == "equal");
			});
			registerTest("Toolbar", "Preserve toolbar distribution", mandatory, [this]() {
				CPanel f;
				f.buttons("<button/><button/>", R"(distribution="toolbar")");
				assertTrue(str(attrs(widget(f.render())), "buttondistribution") == "toolbar");
			});
			registerTest("InvalidLayout", "Reject unrecognized layouts", mandatory, [this]() {
				CPanel f;
				expectError(LIBMC_ERROR_INVALIDBUTTONDISTRIBUTION, [&]() {
					f.buttons("<button/>", R"(distribution="diagonal")");
				});
			});
			registerTest("InvalidButton", "Require addressable button names", mandatory, [this]() {
				CPanel f;
				expectError(LIBMC_ERROR_INVALIDBUTTONNAME, [&]() {
					f.buttons(R"(<button name="bad name"/>)");
				});
			});
			registerTest("LayoutCollision", "Protect names across layout elements", mandatory, [this]() {
				CPanel f;
				expectError(LIBMC_ERROR_DUPLICATEBUTTONNAME, [&]() {
					f.buttons(R"(<button name="save"/><spacer name="save"/>)");
				});
			});
			registerTest("Order", "Keep toolbar layout elements in order", mandatory, [this]() {
				CPanel f;
				f.buttons(R"(<button/><spacer/><spring/><button/>)", R"(distribution="toolbar")");
				auto doc = f.render();
				auto& strip = widget(doc);
				assertTrue(str(attrs(child(strip)), "kind") == "button" && str(attrs(child(strip, 1)), "kind") == "spacer");
				assertTrue(str(attrs(child(strip, 2)), "kind") == "spring" && str(attrs(child(strip, 3)), "kind") == "button");
			});
			registerTest("GeneratedName", "Avoid collisions with generated names", mandatory, [this]() {
				CPanel f;
				f.buttons(R"(<button name="button1"/><button/>)");
				auto id = str(child(widget(f.render()), 1), "uuid");
				assertTrue(str(f.invoke("inspect", id), "sender") == "home.actions.button2");
			});
			registerTest("Visibility", "Keep disabled and hidden controls distinct", mandatory, [this]() {
				CPanel f;
				f.buttons(R"(<button disabled="1"/><button visible="0"/>)");
				auto doc = f.render();
				auto& first = attrs(child(widget(doc)));
				assertTrue(member(first, "disabled") == true && member(first, "visible") == true);
				assertTrue(member(attrs(child(widget(doc), 1)), "visible") == false);
			});
			registerTest("SessionVisibility", "Bind a button to an operator preference", mandatory, [this]() {
				CPanel f;
				f.buttons(R"(<button sync:visible="session.active"/>)");
				auto first = f.render();
				f.auth->getFrontendState()->setSessionVariableAsBool("active", false);
				assertTrue(member(attrs(child(widget(first))), "visible") == true && member(attrs(child(widget(f.render()))), "visible") == false);
			});
			registerTest("Hint", "Update a bound tooltip", mandatory, [this]() {
				CPanel f;
				f.buttons(R"(<button sync:hint="session.label"/>)");
				f.render();
				f.auth->getFrontendState()->setSessionVariable("label", "Run job");
				assertTrue(str(attrs(child(widget(f.render()))), "hint") == "Run job");
			});
			registerTest("LayoutMetadata", "Preserve style and width", mandatory, [this]() {
				CPanel f;
				f.buttons(R"(<button variant="primary" width="88"/>)");
				auto doc = f.render();
				auto& a = attrs(child(widget(doc)));
				assertTrue(str(a, "variant") == "primary" && str(a, "width") == "88");
			});
			registerTest("Icon", "Resolve a packaged button icon", mandatory, [this]() {
				CPanel f;
				f.package();
				f.buttons(R"(<button iconresource="favicon.png"/>)");
				auto doc = f.render();
				assertTrue(str(attrs(child(widget(doc))), "iconresource") == f.resources->findEntryByName("favicon.png", true)->getUUID());
			});
			registerTest("MissingIcon", "Avoid publishing an unknown icon name", mandatory, [this]() {
				CPanel f;
				f.buttons(R"(<button iconresource="missing"/>)");
				assertTrue(str(attrs(child(widget(f.render()))), "iconresource").empty());
			});
			registerTest("Target", "Preserve a callback and its navigation target", mandatory, [this]() {
				CPanel f;
				f.buttons(R"(<button name="go" event="inspect" targetpage="home"/>)");
				auto doc = f.render();
				auto& a = attrs(child(widget(doc)));
				assertTrue(str(a, "event") == "inspect" && str(a, "targetpage") == "home");
			});
		}
	};

	class CUIComponentIntegrationTests : public CBehaviorTests {
	public:
		std::string getTestGroupName() override { return "UIComponentIntegration"; }

		void registerTests() override
		{
			const auto mandatory = eUnitTestCategory::utMandatoryPass;
			registerTest("OperatorWorkflow", "Process a part from the operator view", mandatory, [this]() {
				CStationUI f;
				f.bindJob();
				auto before = f.snapshot();
				auto part = Utils::createUUID();
				f.selectPart(part, "processpart");
				assertTrue(f.process() == part);
				auto after = f.snapshot();
				auto patch = AMC::CUIFrontendPatch::createDiff(before, after);
				patch.applyTo(before);
				assertTrue(str(attrs(widget(f.render(), 1)), "activestate") == "run" && before.equals(after));
			});
			registerTest("InitialState", "Show the initialized state", mandatory, [this]() {
				CStationUI f;
				auto doc = f.render();
				assertTrue(f.station.machine.getCurrentStateName() == "idle" && str(attrs(widget(doc, 1)), "activestate") == "idle");
			});
			registerTest("Dispatch", "Keep UI dispatch separate from execution", mandatory, [this]() {
				CStationUI f;
				auto part = Utils::createUUID();
				auto result = f.selectPart(part, "processpart");
				assertTrue(str(result, "part") == part && f.station.machine.getCurrentStateName() == "idle");
			});
			registerTest("Order", "Preserve queued part order", mandatory, [this]() {
				CStationUI f;
				auto a = Utils::createUUID(), b = Utils::createUUID();
				f.selectPart(a, "processpart");
				f.selectPart(b, "processpart");
				assertTrue(f.process() == a);
				assertTrue(f.process() == b);
			});
			registerTest("SelectionSnapshot", "Keep the queued selection after deselection", mandatory, [this]() {
				CStationUI f;
				auto part = Utils::createUUID();
				f.selectPart(part, "processpart");
				f.selectPart(Utils::createEmptyUUID());
				assertTrue(f.selected() == Utils::createEmptyUUID() && f.process() == part);
			});
			registerTest("SessionSelection", "Separate the current part across sessions", mandatory, [this]() {
				CStationUI f;
				auto first = f.auth;
				auto a = Utils::createUUID(), b = Utils::createUUID();
				f.selectPart(a);
				f.auth = f.session();
				assertTrue(f.selected() == Utils::createEmptyUUID());
				f.selectPart(b);
				assertTrue(f.selected() == b);
				f.auth = first;
				assertTrue(f.selected() == a);
			});
			registerTest("SharedState", "Share physical machine state across sessions", mandatory, [this]() {
				CStationUI f;
				f.selectPart(Utils::createUUID(), "processpart");
				f.process();
				f.auth = f.session();
				assertTrue(str(attrs(widget(f.render(), 1)), "activestate") == "run" && f.selected() == Utils::createEmptyUUID());
			});
			registerTest("SessionBuild", "Resolve builds independently for each operator", mandatory, [this]() {
				CStationUI f;
				auto a = Utils::createUUID(), b = Utils::createUUID();
				f.auth->getFrontendState()->setSessionVariableAsUUID("build", a);
				auto first = f.render();
				f.auth = f.session();
				f.auth->getFrontendState()->setSessionVariableAsUUID("build", b);
				assertTrue(str(attrs(widget(first)), "builduuid") == a && str(attrs(widget(f.render())), "builduuid") == b);
			});
			registerTest("ClearBuild", "Deselect when the current build is closed", mandatory, [this]() {
				CStationUI f;
				f.bindJob();
				f.selectPart(Utils::createUUID());
				f.auth->getFrontendState()->setSessionVariableAsUUID("build", "");
				auto doc = f.render();
				assertTrue(str(attrs(widget(doc)), "builduuid") == Utils::createEmptyUUID() && f.selected() == Utils::createEmptyUUID());
			});
			registerTest("Version", "Resolve the job to its storage stream", mandatory, [this]() {
				CStationUI f;
				auto stream = f.bindJob();
				auto first = f.render();
				f.system->toolpathHandler()->disablePart(stream, Utils::createUUID());
				assertTrue(member(attrs(widget(first)), "partstateversion") == 0 && member(attrs(widget(f.render())), "partstateversion") == 1);
			});
			registerTest("VersionIsolation", "Ignore activity on other streams", mandatory, [this]() {
				CStationUI f;
				f.bindJob();
				f.system->toolpathHandler()->disablePart(Utils::createUUID(), Utils::createUUID());
				assertTrue(member(attrs(widget(f.render())), "partstateversion") == 0);
			});
			registerTest("EnableAll", "Publish a fresh version when parts are enabled", mandatory, [this]() {
				CStationUI f;
				auto stream = f.bindJob();
				f.system->toolpathHandler()->disablePart(stream, Utils::createUUID());
				f.render();
				f.system->toolpathHandler()->enableAllParts(stream);
				assertTrue(member(attrs(widget(f.render())), "partstateversion") == 2);
			});
			registerTest("CombinedPatch", "Serialize machine and part changes together", mandatory, [this]() {
				CStationUI f;
				auto stream = f.bindJob();
				auto first = f.snapshot();
				f.selectPart(Utils::createUUID(), "processpart");
				f.process();
				f.system->toolpathHandler()->disablePart(stream, Utils::createUUID());
				auto last = f.snapshot();
				auto patch = AMC::CUIFrontendPatch::createDiff(first, last);
				patch.applyTo(first);
				assertTrue(patch.getChanges().size() == 2 && first.equals(last));
			});
			registerTest("MachineOnly", "Limit a machine transition to the graph", mandatory, [this]() {
				CStationUI f;
				auto graph = str(widget(f.render(), 1), "uuid");
				auto before = f.snapshot();
				f.selectPart(Utils::createUUID(), "processpart");
				f.process();
				auto diff = AMC::CUIFrontendPatch::createDiff(before, f.snapshot());
				assertTrue(diff.getChanges().size() == 1 && diff.getChanges().at(graph).count("activestate") == 1);
			});
			registerTest("TwoOperators", "Keep command identities when operators alternate", mandatory, [this]() {
				CStationUI f;
				auto a = Utils::createUUID(), b = Utils::createUUID();
				f.selectPart(a, "processpart");
				f.auth = f.session();
				f.selectPart(b, "processpart");
				assertTrue(f.process() == a);
				assertTrue(f.process() == b);
			});
			registerTest("CustomPatch", "Reconstruct a changed custom property", mandatory, [this]() {
				CPanel f;
				f.properties(R"(<property name="mode" type="string" sync:value="session.label"/>)");
				auto first = f.snapshot();
				f.auth->getFrontendState()->setSessionVariable("label", "manual");
				auto last = f.snapshot();
				auto patch = AMC::CUIFrontendPatch::createDiff(first, last);
				patch.applyTo(first);
				assertTrue(patch.getChanges().size() == 1 && first.equals(last));
			});
			registerTest("EventPatch", "Reconstruct a submitted custom parameter", mandatory, [this]() {
				CPanel f;
				f.submit(R"(<eventparameter name="value" default="old"/>)");
				auto first = f.snapshot();
				f.postValue("new");
				auto last = f.snapshot();
				auto patch = AMC::CUIFrontendPatch::createDiff(first, last);
				patch.applyTo(first);
				assertTrue(!patch.getChanges().empty() && first.equals(last));
			});
			registerTest("ImagePatch", "Remove an optional image constraint by patch", mandatory, [this]() {
				CPanel f;
				f.image(R"(resource="logo" sync:maxwidth="session.label")");
				f.auth->getFrontendState()->setSessionVariable("label", "360");
				auto first = f.snapshot();
				f.auth->getFrontendState()->setSessionVariable("label", "");
				auto last = f.snapshot();
				auto patch = AMC::CUIFrontendPatch::createDiff(first, last);
				patch.applyTo(first);
				assertTrue(!patch.getChanges().empty() && first.equals(last));
			});
			registerTest("SharedBinding", "Update two widgets from one session variable", mandatory, [this]() {
				CPanel f;
				f.configure(R"(<partlist name="parts" sync:loadingtext="session.label"/><buttongroup name="bar"><button sync:caption="session.label"/></buttongroup>)", f.variables());
				f.render();
				f.auth->getFrontendState()->setSessionVariable("label", "Wait");
				auto doc = f.render();
				assertTrue(str(attrs(widget(doc)), "loadingtext") == "Wait" && str(attrs(child(widget(doc, 1))), "caption") == "Wait");
			});
			registerTest("ScopeReturn", "Catch up after leaving a page", mandatory, [this]() {
				CStationUI f;
				std::set<std::string> empty;
				auto hidden = f.render(&empty);
				f.selectPart(Utils::createUUID(), "processpart");
				f.process();
				assertTrue(!entry(hidden, "pages").HasMember("modules") && str(attrs(widget(f.render(), 1)), "activestate") == "run");
			});
		}
	};
}

void AMCUnitTest::CUnitTests::registerUIIntegrityTests()
{
	registerTestGroup(std::make_shared<CUIPartListTests>());
	registerTestGroup(std::make_shared<CUIImageTests>());
	registerTestGroup(std::make_shared<CUIStateMachineGraphTests>());
	registerTestGroup(std::make_shared<CUILogsTests>());
	registerTestGroup(std::make_shared<CUICustomPagesTests>());
	registerTestGroup(std::make_shared<CUICustomEventsTests>());
	registerTestGroup(std::make_shared<CUIButtonGroupTests>());
	registerTestGroup(std::make_shared<CUIComponentIntegrationTests>());
}
