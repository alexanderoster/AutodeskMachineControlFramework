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
#include "amc_api_handler_apidocs.hpp"
#include "amc_ui_clientaction.hpp"

namespace AMCUnitTest {
namespace {
	bool flag(const JSON& doc, const char* key)
	{
		auto& value = member(doc, key);
		if (!value.IsBool())
			throw std::runtime_error(std::string("Expected boolean field ") + key);
		return value.GetBool();
	}

	rapidjson::Document dispatch(AMC::PAPI api, AMC::PAPIAuth auth, const std::string& path, const std::string& body,
		uint32_t status, Request method, AMC::CAPIFormFields fields = {})
	{
		auto result = api->handleRequest("api/" + path, method, reinterpret_cast<const uint8_t*>(body.data()),
			body.size(), fields, auth, nullptr);
		std::string json(reinterpret_cast<const char*>(result->getStreamData()), result->getStreamSize());
		if (result->getHTTPCode() != status)
			throw std::runtime_error(path + " returned " + std::to_string(result->getHTTPCode()) + " " + json);
		return parseJSON(json);
	}

	struct CRequestFixture : CEnvironmentFixture, CUIContext {
		using CEnvironmentFixture::parameters;

		explicit CRequestFixture(bool parameterList = false) : CUIContext(system()->uiHandler())
		{
			if (parameterList) {
				auto group = parameters->addGroup("job", "Job");
				group->addNewIntParameter("count", "Copies", 2);
				group->addNewStringParameter("label", "Label", "A");
				system()->stateMachineData()->registerParameterHandler("main", parameters, clock);
				configure(R"(<parameterlist name="params" editevent="inspect">
					<entry statemachine="main" group="job" editable="1" min="0" max="9" step="1"/></parameterlist>)");
			}
			else
				configureForm();
			auth = std::make_shared<AMC::CAPIAuth>(Utils::createUUID(), std::string(64, 'b'), user, true, auth->getFrontendState());
		}

		rapidjson::Document send(const std::string& path, const std::string& body = "{}", uint32_t status = 200,
			Request method = Request::rtPost, AMC::CAPIFormFields fields = {})
		{
			return dispatch(api(), auth, path, body, status, method, fields);
		}

		rapidjson::Document status(const std::string& since = "", const std::string& pages = "*", const std::string& dialogs = "")
		{
			AMC::CAPIFormFields query;
			if (!since.empty())
				query.addRequestParameter("since", since);
			if (pages != "*")
				query.addRequestParameter("pages", pages);
			if (!dialogs.empty())
				query.addRequestParameter("dialogs", dialogs);
			return send("frontend", "", 200, Request::rtGet, query);
		}

		std::string revision(const std::string& pages = "*")
		{
			return std::to_string(numberField(status("", pages), "revision"));
		}

		std::string enqueue()
		{
			return auth->getFrontendState()->enqueueClientAction(std::make_shared<AMC::CUIClientAction_ActivatePage>("home"), "");
		}

		rapidjson::Document claim(const std::string& id, uint32_t code = 200)
		{
			return send("frontend/actions/" + id + "/claim", "", code);
		}

		std::string scope(const std::string& pages)
		{
			return R"({"client":")" + Utils::createUUID() + R"(","pages":")" + pages + R"(","dialogs":"confirm"})";
		}

		std::string metrics(const std::string& count = "2", const std::string& extra = "")
		{
			return R"({"intervalstart":100,"intervalend":200,"requestcount":)" + count +
				R"(,"sumduration":3,"minduration":1,"maxduration":2,"sumsqduration":5)" + extra + "}";
		}

		rapidjson::Document list(const std::string& definition = "", const std::string& rows = "",
			const std::string& values = "", uint32_t code = 200)
		{
			auto id = str(item(rootModule(render())), "uuid");
			AMC::CAPIFormFields query;
			if (!definition.empty())
				query.addRequestParameter("definitionhash", definition);
			if (!rows.empty())
				query.addRequestParameter("rows", rows);
			if (!values.empty())
				query.addRequestParameter("valueshash", values);
			auto path = "frontend/parameterlist/" + id + (definition.empty() ? "" : "/values");
			return send(path, "", code, Request::rtGet, query);
		}

		std::string form(const std::string& value)
		{
			auto id = fieldID();
			return R"({"eventname":"apply","senderuuid":")" + id + R"(","formvalues":{")" + id + R"(":)" + value + "}}";
		}

		std::string label()
		{
			return auth->getFrontendState()->getSessionVariable("label");
		}

		std::string fieldID()
		{
			auto doc = render();
			return str(child(item(rootModule(doc))), "uuid");
		}
	};

	struct CSetupFixture : CMachineContextFixture {
		AMC::PAPIAuth auth = std::make_shared<AMC::CAPIAuth>(Utils::createUUID(), std::string(64, 'a'),
			AMC::CUserInformation::makeEmpty(), false, nullptr);

		explicit CSetupFixture(const std::string& mode = "server", bool supplyCode = true)
		{
			setup(mode, supplyCode);
		}

		explicit CSetupFixture(CTemporaryDatabase& backing) : CMachineContextFixture(backing)
		{
			setup("server", true);
		}

		void setup(const std::string& mode, bool supplyCode)
		{
			auth->setClientAddress("127.0.0.1");
			if (supplyCode)
				context.SetFirstRunSetupCode("ABC1-DEF2");
			context.ParseConfiguration(R"(<testdefinition xmlns="http://schemas.autodesk.com/amc/testdefinitions/2020/02">
				<accesscontrol><permissions><permission identifier="manage" displayname="Manage" description="Users"/></permissions>
				<roles default="operator"><role identifier="operator" displayname="Operator" description="Operate"/>
				<role identifier="admin" displayname="Admin" description="Manage"><permission identifier="manage"/></role></roles>
				<firstrun adminrole="admin" setupcode=")" + mode + R"(" welcometitle="Setup" welcometext="Welcome">
				<nextstep text="Configure" page="config"/></firstrun></accesscontrol></testdefinition>)");
		}

		rapidjson::Document info(const std::string& path = "firstrun")
		{
			return dispatch(api(), auth, path, "", 200, Request::rtGet);
		}

		std::string details(const std::string& login = "manager", const std::string& code = "ABC1-DEF2",
			const std::string& extra = "")
		{
			return R"({"setupcode":")" + code + R"(","login":")" + login + R"(","salt":")" + std::string(64, 'a') +
				R"(","passwordhash":")" + std::string(64, 'b') + R"(")" + extra + "}";
		}

		rapidjson::Document create(const std::string& body, uint32_t status = 200, const std::string& path = "firstrun/admin")
		{
			return dispatch(api(), auth, path, body, status, Request::rtPost);
		}
	};

	struct CUploadFixture : CConfiguredAPI {
		using CConfiguredAPI::CConfiguredAPI;
		const Bytes data{1, 2, 3, 4};

		std::string begin()
		{
			auto doc = request(Request::rtPost, "api/upload",
				R"({"name":"test.3mf","mimetype":"application/3mf","context":"file","size":4})");
			return str(doc, "streamuuid");
		}

		rapidjson::Document chunk(const std::string& id, const Bytes& bytes, const std::string& offset = "0",
			uint32_t code = 200, const std::string& size = "")
		{
			AMC::CAPIFormFields fields;
			fields.addDataField("data", std::make_shared<Bytes>(bytes));
			fields.addStringField("size", size.empty() ? std::to_string(bytes.size()) : size);
			fields.addStringField("offset", offset);
			return request(Request::rtPut, "api/upload/" + id, "", code, true, fields);
		}

		std::string checksum()
		{
			return Utils::calculateSHA256FromData(data.data(), data.size());
		}

		std::string completion(const std::string& id)
		{
			return R"({"streamuuid":")" + id + R"(","sha256":")" + checksum() + R"(","context":"file"})";
		}

		rapidjson::Document cancel(const std::string& id)
		{
			return request(Request::rtPost, "api/upload/cancel", R"({"streamuuid":")" + id + R"("})");
		}

		Bytes saved(const std::string& id)
		{
			Bytes bytes;
			storage->RetrieveStream(id)->GetContent(bytes);
			return bytes;
		}
	};

	struct CDocsFixture {
		AMC::CAPIHandler_APIDocs docs{"test"};

		std::string patch(const std::string& base, const std::string& custom)
		{
			docs.setCustomDocumentationJSON(custom);
			Bytes buf;
			docs.patchAPIJSON(base, buf);
			return std::string(buf.begin(), buf.end());
		}
	};
}

	class CExternalEventAPITests : public CEnvironmentChecks {
	public:
		std::string getTestGroupName() override { return "ExternalEventAPI"; }

		void registerTests() override
		{
			const auto mandatory = eUnitTestCategory::utMandatoryPass;
			registerTest("Protocol", "Identify external responses", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.send("ext/inspect");
				assertTrue(str(doc, "protocol") == "com.autodesk.machinecontrol.external");
			});
			registerTest("Sender", "Identify senderless events", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.send("ext/inspect");
				assertTrue(str(doc, "sender").empty() && str(doc, "senderid") == Utils::createEmptyUUID());
			});
			registerTest("CaseFold", "Normalize mixed case event names", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.send("ext/EcHo", R"({"message":"PartA"})");
				assertTrue(str(doc, "message") == "PartA");
			});
			registerTest("Escapes", "Round trip escaped text", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.send("ext/echo", R"({"message":"a\"b\nc"})");
				assertTrue(str(doc, "message") == "a\"b\nc");
			});
			registerTest("EmptyText", "Accept an explicit empty message", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.send("ext/echo", R"({"message":""})");
				assertTrue(str(doc, "message").empty());
			});
			registerTest("NestedInput", "Read objects and lists together", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.send("ext/nested", R"({"job":{"name":"Part"},"items":["A","B"]})");
				assertTrue(str(doc, "job") == "Part" && str(doc, "first") == "A");
			});
			registerTest("LargeInteger", "Keep counters wider than 32 bits", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.send("ext/values");
				assertTrue(member(doc, "total").IsInt64() && member(doc, "total").GetInt64() == 5000000000LL);
			});
			registerTest("ScalarTypes", "Keep flags and measurements typed", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.send("ext/values");
				assertTrue(flag(doc, "enabled") && member(doc, "speed") == 0.125);
			});
			registerTest("ObjectResult", "Preserve nested result fields", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.send("ext/values");
				assertTrue(str(member(doc, "data"), "name") == "ok" && !doc.HasMember("name"));
			});
			registerTest("MixedArray", "Preserve mixed array order", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.send("ext/values");
				assertTrue(entry(doc, "items") == "first" && str(entry(doc, "items", 1), "unit") == "mm");
			});
			registerTest("ReservedHeader", "Protect protocol and version", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.send("ext/reserved");
				assertTrue(str(doc, "protocol") == "com.autodesk.machinecontrol.external" && str(doc, "version") == str(f.send("ext/inspect"), "version"));
			});
			registerTest("ReservedActions", "Separate client commands from data", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.send("ext/reserved");
				assertTrue(!doc.HasMember("actions") && !doc.HasMember("contentupdate"));
			});
			registerTest("Navigation", "Deliver actions in order", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.send("ext/close");
				assertTrue(str(entry(doc, "actions"), "action") == "closemodaldialog" && str(entry(doc, "actions", 1), "pagename") == "home");
			});
			registerTest("NoActions", "Omit inactive action lists", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.send("ext/inspect");
				assertTrue(doc.HasMember("sender") && !doc.HasMember("actions"));
			});
			registerTest("MissingName", "Reject a bare external route", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.send("ext", R"({})", 400);
				assertTrue(numberField(doc, "errorcode") == LIBMC_ERROR_INVALIDEVENTNAME);
			});
			registerTest("InvalidName", "Reject extra path segments", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.send("ext/echo/extra", R"({})", 400);
				assertTrue(numberField(doc, "errorcode") == LIBMC_ERROR_INVALIDEVENTNAME);
			});
			registerTest("MalformedBody", "Stop on incomplete JSON", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.send("ext/inspect", R"({)", 400);
				assertTrue(numberField(doc, "errorcode") == LIBMC_ERROR_COULDNOTPARSEJSONREQUEST);
			});
			registerTest("ArrayBody", "Require named parameters", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.send("ext/inspect", R"([])", 400);
				assertTrue(numberField(doc, "errorcode") == LIBMC_ERROR_COULDNOTPARSEJSONREQUEST);
			});
			registerTest("UnknownPlugin", "Report unknown events", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.send("ext/absent", R"({})", 400);
				assertTrue(numberField(doc, "errorcode") != 0 && !str(doc, "errormessage").empty());
			});
			registerTest("MissingMessage", "Report missing plugin arguments", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.send("ext/echo", R"({})", 400);
				assertTrue(numberField(doc, "errorcode") != 0 && !doc.HasMember("message"));
			});
			registerTest("NumericMessage", "Reject implicit conversion to text", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.send("ext/echo", R"({"message":17})", 400);
				assertTrue(numberField(doc, "errorcode") != 0 && !str(doc, "errormessage").empty());
			});
			registerTest("PartialResult", "Discard values written before failure", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.send("ext/nested", R"({"job":{"name":"P"}})", 400);
				assertTrue(!doc.HasMember("sender") && !doc.HasMember("job") && doc.HasMember("errormessage"));
			});
			registerTest("FailureDetail", "Preserve ordinary plugin diagnostics", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.send("ext/fail", R"({})", 400);
				assertTrue(str(doc, "errormessage").find("Dispatch failed") != std::string::npos);
			});
			registerTest("Authorization", "Require a session before dispatch", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.request(Request::rtPost, "api/ext/inspect", "{}", 403, false);
				assertTrue(numberField(doc, "errorcode") == LIBMC_ERROR_SESSIONNOTAUTHORIZED);
			});
			registerTest("RawBody", "Route external data as JSON", mandatory, [this]() {
				CRequestFixture f;
				assertTrue(f.api()->expectsRawBody("api/ext/echo", Request::rtPost));
			});
		}
	};

	class CFirstRunAPITests : public CEnvironmentChecks {
	public:
		std::string getTestGroupName() override { return "FirstRunAPI"; }

		void registerTests() override
		{
			const auto mandatory = eUnitTestCategory::utMandatoryPass;
			registerTest("Welcome", "Read the configured introduction", mandatory, [this]() {
				CSetupFixture f;
				auto doc = f.info();
				assertTrue(str(doc, "welcometitle") == "Setup" && str(doc, "welcometext") == "Welcome");
			});
			registerTest("Available", "Offer setup when ready", mandatory, [this]() {
				CSetupFixture f;
				auto doc = f.info();
				assertTrue(flag(doc, "firstrun") && flag(doc, "available") && str(doc, "unavailablereason").empty());
			});
			registerTest("ServerCode", "Describe the code source", mandatory, [this]() {
				CSetupFixture f;
				auto doc = f.info();
				assertTrue(flag(doc, "setupcoderequired") && str(doc, "setupcodesource") == "server" && !doc.HasMember("setupcode"));
			});
			registerTest("Role", "Display the administrator role", mandatory, [this]() {
				CSetupFixture f;
				auto doc = f.info();
				assertTrue(str(member(doc, "adminrole"), "identifier") == "admin" && str(member(doc, "adminrole"), "displayname") == "Admin");
			});
			registerTest("Permissions", "Describe administrator permissions", mandatory, [this]() {
				CSetupFixture f;
				auto doc = f.info();
				assertTrue(str(entry(member(doc, "adminrole"), "permissions"), "identifier") == "manage");
			});
			registerTest("NextStep", "Expose the next setup step", mandatory, [this]() {
				CSetupFixture f;
				auto doc = f.info();
				assertTrue(str(entry(doc, "nextsteps"), "text") == "Configure" && str(entry(doc, "nextsteps"), "page") == "config");
			});
			registerTest("Policy", "Expose password and language options", mandatory, [this]() {
				CSetupFixture f;
				auto doc = f.info();
				assertTrue(member(doc, "languages").IsArray() && member(member(doc, "passwordpolicy"), "minimumlength").IsUint() && member(member(doc, "passwordpolicy"), "requiredigit").IsBool());
			});
			registerTest("Query", "Accept a query on the setup URL", mandatory, [this]() {
				CSetupFixture f;
				auto doc = f.info("firstrun/?view=welcome");
				assertTrue(str(doc, "protocol") == "com.autodesk.machinecontrol.firstrun" && flag(doc, "firstrun"));
			});
			registerTest("MissingCode", "Explain unavailable setup", mandatory, [this]() {
				CSetupFixture f("server", false);
				auto doc = f.info();
				assertTrue(!flag(doc, "available") && str(doc, "unavailablereason") == "nosetupcode");
			});
			registerTest("Generated", "Describe generated setup codes", mandatory, [this]() {
				CSetupFixture f("generated", false);
				auto doc = f.info();
				assertTrue(flag(doc, "setupcoderequired") && str(doc, "setupcodesource") == "generated" && !doc.HasMember("setupcode"));
			});
			registerTest("Local", "Allow local setup", mandatory, [this]() {
				CSetupFixture f("localhost", false);
				auto doc = f.info();
				assertTrue(flag(doc, "available") && !flag(doc, "setupcoderequired"));
			});
			registerTest("Remote", "Describe local setup restrictions", mandatory, [this]() {
				CSetupFixture f("localhost", false);
				f.auth->setClientAddress("192.0.2.1");
				auto doc = f.info();
				assertTrue(!flag(doc, "available") && str(doc, "unavailablereason") == "localonly");
			});
			registerTest("EmptyBody", "Require administrator details", mandatory, [this]() {
				CSetupFixture f;
				auto doc = f.create("", 400);
				assertTrue(numberField(doc, "errorcode") == LIBMC_ERROR_INVALIDPARAM);
				assertTrue(f.model->CreateLoginHandler()->GetActiveUsers()->Count() == 0);
			});
			registerTest("Malformed", "Stop on invalid setup JSON", mandatory, [this]() {
				CSetupFixture f;
				auto doc = f.create("{", 400);
				assertTrue(numberField(doc, "errorcode") == LIBMC_ERROR_COULDNOTPARSEJSONREQUEST);
				assertTrue(f.model->CreateLoginHandler()->GetActiveUsers()->Count() == 0);
			});
			registerTest("WrongCode", "Decline an incorrect code", mandatory, [this]() {
				CSetupFixture f;
				auto doc = f.create(f.details("manager", "WRNG-CODE"), 400);
				assertTrue(numberField(doc, "errorcode") == LIBMC_ERROR_INVALIDSETUPCODE);
				assertTrue(f.model->CreateLoginHandler()->GetActiveUsers()->Count() == 0);
			});
			registerTest("NoCode", "Require the configured code", mandatory, [this]() {
				CSetupFixture f;
				auto doc = f.create("{}", 400);
				assertTrue(numberField(doc, "errorcode") == LIBMC_ERROR_INVALIDSETUPCODE);
				assertTrue(f.model->CreateLoginHandler()->GetActiveUsers()->Count() == 0);
			});
			registerTest("MissingLogin", "Require a login", mandatory, [this]() {
				CSetupFixture f;
				auto doc = f.create(R"({"setupcode":"ABC1-DEF2"})", 400);
				assertTrue(numberField(doc, "errorcode") == LIBMC_ERROR_INVALIDUSERNAME);
				assertTrue(f.model->CreateLoginHandler()->GetActiveUsers()->Count() == 0);
			});
			registerTest("MissingSalt", "Require a salt field", mandatory, [this]() {
				CSetupFixture f;
				auto doc = f.create(R"({"setupcode":"ABC1-DEF2","login":"manager"})", 400);
				assertTrue(numberField(doc, "errorcode") == LIBMC_ERROR_INVALIDPASSWORD);
				assertTrue(f.model->CreateLoginHandler()->GetActiveUsers()->Count() == 0);
			});
			registerTest("MissingHash", "Require a password hash field", mandatory, [this]() {
				CSetupFixture f;
				auto doc = f.create(R"({"setupcode":"ABC1-DEF2","login":"manager","salt":")" + std::string(64, 'a') + R"("})", 400);
				assertTrue(numberField(doc, "errorcode") == LIBMC_ERROR_INVALIDPASSWORD);
				assertTrue(f.model->CreateLoginHandler()->GetActiveUsers()->Count() == 0);
			});
			registerTest("LoginPrefix", "Check the first login character", mandatory, [this]() {
				CSetupFixture f;
				auto doc = f.create(f.details("-admin"), 400);
				assertTrue(numberField(doc, "errorcode") == LIBMC_ERROR_INVALIDUSERNAME);
				assertTrue(f.model->CreateLoginHandler()->GetActiveUsers()->Count() == 0);
			});
			registerTest("LoginSpace", "Reject embedded login spaces", mandatory, [this]() {
				CSetupFixture f;
				auto doc = f.create(f.details("test user"), 400);
				assertTrue(numberField(doc, "errorcode") == LIBMC_ERROR_INVALIDUSERNAME);
				assertTrue(f.model->CreateLoginHandler()->GetActiveUsers()->Count() == 0);
			});
			registerTest("Description", "Validate the user description", mandatory, [this]() {
				CSetupFixture f;
				auto doc = f.create(f.details("manager", "ABC1-DEF2", R"(,"description":"a\nb")"), 400);
				assertTrue(numberField(doc, "errorcode") == LIBMC_ERROR_INVALIDUSERDESCRIPTION);
				assertTrue(f.model->CreateLoginHandler()->GetActiveUsers()->Count() == 0);
			});
			registerTest("Language", "Reject an invalid language identifier", mandatory, [this]() {
				CSetupFixture f;
				auto doc = f.create(f.details("manager", "ABC1-DEF2", R"(,"language":"bad language")"), 400);
				assertTrue(numberField(doc, "errorcode") == LIBMC_ERROR_INVALIDLANGUAGEIDENTIFIER);
				assertTrue(f.model->CreateLoginHandler()->GetActiveUsers()->Count() == 0);
			});
			registerTest("Create", "Return the stored administrator identity", mandatory, [this]() {
				CSetupFixture f;
				auto doc = f.create(f.details());
				assertTrue(flag(doc, "success") && str(doc, "useruuid") == f.model->CreateLoginHandler()->GetUserUUID("manager"));
			});
			registerTest("Trim", "Trim the login before storage", mandatory, [this]() {
				CSetupFixture f;
				f.create(f.details(" manager "), 200, "firstrun/admin/");
				assertTrue(f.model->CreateLoginHandler()->UserExists("manager"));
			});
			registerTest("Completed", "Hide setup details after completion", mandatory, [this]() {
				CSetupFixture f;
				f.create(f.details());
				auto doc = f.info();
				assertTrue(!flag(doc, "firstrun") && !doc.HasMember("adminrole") && !doc.HasMember("setupcodesource"));
			});
			registerTest("Duplicate", "Prevent a second administrator through setup", mandatory, [this]() {
				CSetupFixture f;
				f.create(f.details());
				auto doc = f.create(f.details("another"), 400);
				assertTrue(numberField(doc, "errorcode") == LIBMC_ERROR_FIRSTRUNALREADYCOMPLETED);
				assertTrue(f.model->CreateLoginHandler()->GetActiveUsers()->Count() == 1);
			});
			registerTest("Retry", "Allow correction of rejected details", mandatory, [this]() {
				CSetupFixture f;
				f.create(f.details("-bad"), 400);
				assertTrue(flag(f.create(f.details()), "success"));
			});
			registerTest("Restart", "Keep setup closed across restart", mandatory, [this]() {
				CTemporaryDatabase db;
				{
					CSetupFixture first(db);
					first.create(first.details());
				}
				CSetupFixture second(db);
				assertTrue(!flag(second.info(), "firstrun") && second.model->CreateLoginHandler()->UserExists("manager"));
			});
		}
	};

	class CFrontendAPITests : public CEnvironmentChecks {
	public:
		std::string getTestGroupName() override { return "FrontendAPI"; }

		void registerTests() override
		{
			const auto mandatory = eUnitTestCategory::utMandatoryPass;
			registerTest("Snapshot", "Publish an initial snapshot", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.status();
				assertTrue(numberField(doc, "revision") > 0 && rootModule(doc).IsObject() && !doc.HasMember("base"));
			});
			registerTest("Timing", "Include server processing time", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.status();
				assertTrue(field(doc, "servertime", rapidjson::kNumberType).GetDouble() >= 0);
			});
			registerTest("Patch", "Use the last published revision", mandatory, [this]() {
				CRequestFixture f;
				auto base = f.revision();
				auto doc = f.status(base);
				assertTrue(std::to_string(numberField(doc, "base")) == base && member(doc, "changed").IsObject() && !doc.HasMember("pages"));
			});
			registerTest("InvalidSince", "Ignore malformed revisions", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.status(f.revision() + "x");
				assertTrue(doc.HasMember("pages") && !doc.HasMember("base"));
			});
			registerTest("LongSince", "Bound the revision parser", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.status(std::string(19, '9'));
				assertTrue(doc.HasMember("pages") && !doc.HasMember("base"));
			});
			registerTest("UnknownBase", "Recover from an unknown revision", mandatory, [this]() {
				CRequestFixture f;
				f.status();
				auto doc = f.status("999999");
				assertTrue(doc.HasMember("pages") && !doc.HasMember("base"));
			});
			registerTest("ActivePage", "Include active pages", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.status("", "home");
				assertTrue(str(child(item(rootModule(doc))), "uuid") == f.fieldID());
			});
			registerTest("ScopeChange", "Reset the base when page scope changes", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.status(f.revision(), "home");
				assertTrue(doc.HasMember("pages") && !doc.HasMember("base"));
			});
			registerTest("ScopeOrder", "Normalize repeated page names", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.status(f.revision("home"), "home,,home");
				assertTrue(doc.HasMember("base") && doc.HasMember("changed"));
			});
			registerTest("DialogScope", "Track changes to active dialogs", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.status(f.revision("home"), "home", "confirm");
				assertTrue(doc.HasMember("pages") && !doc.HasMember("base"));
			});
			registerTest("Pending", "List queued actions", mandatory, [this]() {
				CRequestFixture f;
				auto id = f.enqueue();
				auto doc = f.status();
				assertTrue(str(entry(doc, "pendingactions"), "actionuuid") == id && str(entry(doc, "pendingactions"), "pagename") == "home");
			});
			registerTest("Claim", "Acknowledge a pending action", mandatory, [this]() {
				CRequestFixture f;
				auto id = f.enqueue();
				auto doc = f.claim(id);
				assertTrue(flag(doc, "claimed") && str(doc, "actionuuid") == id);
			});
			registerTest("DuplicateClaim", "Grant an action only once", mandatory, [this]() {
				CRequestFixture f;
				auto id = f.enqueue();
				f.claim(id);
				assertTrue(numberField(f.claim(id, 409), "errorcode") == LIBMC_ERROR_CLIENTACTIONALREADYCLAIMED);
			});
			registerTest("UnknownClaim", "Keep existing actions on a failed claim", mandatory, [this]() {
				CRequestFixture f;
				auto id = f.enqueue();
				f.claim(Utils::createUUID(), 409);
				assertTrue(flag(f.claim(id), "claimed"));
			});
			registerTest("Ticket", "Issue a short lived stream ticket", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.send("frontend/streamticket", "");
				assertTrue(!str(doc, "ticket").empty() && numberField(doc, "lifetime") == 30);
			});
			registerTest("ScopedTicket", "Apply scope during ticket creation", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.send("frontend/streamticket", f.scope("home"));
				assertTrue(!str(doc, "ticket").empty());
			});
			registerTest("RenewTicket", "Issue distinct tickets on renewal", mandatory, [this]() {
				CRequestFixture f;
				auto first = str(f.send("frontend/streamticket"), "ticket");
				assertTrue(first != str(f.send("frontend/streamticket"), "ticket"));
			});
			registerTest("EmptyScope", "Require a scope payload", mandatory, [this]() {
				CRequestFixture f;
				assertTrue(numberField(f.send("frontend/streamscope", "", 400), "errorcode") == LIBMC_ERROR_INVALIDPARAM);
			});
			registerTest("NoClient", "Require a scope owner", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.send("frontend/streamscope", R"({"pages":"home"})", 400);
				assertTrue(numberField(doc, "errorcode") == LIBMC_ERROR_INVALIDPARAM);
			});
			registerTest("ScopeLength", "Limit scope text length", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.send("frontend/streamscope", f.scope(std::string(16385, 'x')), 400);
				assertTrue(numberField(doc, "errorcode") == LIBMC_ERROR_INVALIDPARAM);
			});
			registerTest("ScopeCount", "Limit distinct scope names", mandatory, [this]() {
				CRequestFixture f;
				std::string pages;
				for (int i = 0; i < 257; ++i)
					pages += "p" + std::to_string(i) + ",";
				auto doc = f.send("frontend/streamscope", f.scope(pages), 400);
				assertTrue(numberField(doc, "errorcode") == LIBMC_ERROR_INVALIDPARAM);
			});
			registerTest("ScopeDuplicates", "Count only distinct pages", mandatory, [this]() {
				CRequestFixture f;
				std::string pages;
				for (int i = 0; i < 257; ++i)
					pages += "home,";
				auto doc = f.send("frontend/streamscope", f.scope(pages));
				assertTrue(str(doc, "protocol") == "com.autodesk.machinecontrol.frontend");
			});
			registerTest("Metrics", "Record a polling interval", mandatory, [this]() {
				CRequestFixture f;
				assertTrue(flag(f.send("frontend/metrics", f.metrics()), "recorded"));
			});
			registerTest("MetricsDetails", "Accept optional metrics", mandatory, [this]() {
				CRequestFixture f;
				auto body = f.metrics("2", R"(,"label":"poll","payloadsum":30,"payloadmax":20,"serverbuildsum":1.5)");
				assertTrue(flag(f.send("frontend/metrics", body), "recorded"));
			});
			registerTest("MetricsCount", "Bound the request counter", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.send("frontend/metrics", f.metrics("4294967296"), 400);
				assertTrue(numberField(doc, "errorcode") == LIBMC_ERROR_INVALIDPARAM);
			});
			registerTest("MetricsPayload", "Validate optional byte counts", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.send("frontend/metrics", f.metrics("2", R"(,"payloadsum":-1)"), 400);
				assertTrue(numberField(doc, "errorcode") == LIBMC_ERROR_INVALIDPARAM);
			});
			registerTest("Definition", "Publish row definitions", mandatory, [this]() {
				CRequestFixture f(true);
				auto doc = f.list();
				assertTrue(str(entry(doc, "entries"), "paramName") == "count" && entry(doc, "values") == "2");
			});
			registerTest("RowOrder", "Respect requested row order", mandatory, [this]() {
				CRequestFixture f(true);
				auto doc = f.list(str(f.list(), "definitionhash"), "1,0");
				assertTrue(entry(doc, "values") == "A" && entry(doc, "values", 1) == "2");
			});
			registerTest("Unchanged", "Suppress unchanged parameter values", mandatory, [this]() {
				CRequestFixture f(true);
				auto hash = str(f.list(), "definitionhash");
				auto values = f.list(hash, "0-1");
				auto doc = f.list(hash, "0-1", str(values, "valueshash"));
				assertTrue(flag(doc, "unchanged") && !doc.HasMember("values"));
			});
			registerTest("InvalidRow", "Reject invalid parameter row indices", mandatory, [this]() {
				CRequestFixture f(true);
				auto doc = f.list(str(f.list(), "definitionhash"), "2", "", 400);
				assertTrue(numberField(doc, "errorcode") == LIBMC_ERROR_INVALIDINDEX);
			});
		}
	};

	class CValidationAPITests : public CEnvironmentChecks {
	public:
		std::string getTestGroupName() override { return "ValidationAPI"; }

		void registerTests() override
		{
			const auto mandatory = eUnitTestCategory::utMandatoryPass;
			registerTest("Structured", "Return errors keyed by field", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.send("validate", R"({"eventname":"reject"})");
				assertTrue(!flag(doc, "valid") && str(member(doc, "errors"), "title") == "Required" && str(member(doc, "errors"), "count") == "Positive");
			});
			registerTest("Plain", "Support plain validation messages", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.send("validate", R"({"eventname":"plain"})");
				assertTrue(!flag(doc, "valid") && str(doc, "errors") == "Required");
			});
			registerTest("ArrayFallback", "Treat nonobject error JSON as text", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.send("validate", R"({"eventname":"arrayerror"})");
				assertTrue(!flag(doc, "valid") && str(doc, "errors") == "[]");
			});
			registerTest("BrokenJSON", "Keep incomplete error details readable", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.send("validate", R"({"eventname":"broken"})");
				assertTrue(!flag(doc, "valid") && str(doc, "errors") == "{");
			});
			registerTest("Success", "Accept senderless validation", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.send("validate", R"({"eventname":"inspect"})");
				assertTrue(flag(doc, "valid") && !doc.HasMember("errors"));
			});
			registerTest("PluginFailure", "Distinguish dispatch failures from field errors", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.send("validate", R"({"eventname":"fail"})", 400);
				assertTrue(numberField(doc, "errorcode") != 0 && !doc.HasMember("valid") && str(doc, "message").find("Dispatch failed") != std::string::npos);
			});
			registerTest("UnknownEvent", "Fail on unresolved validation events", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.send("validate", R"({"eventname":"absent"})", 400);
				assertTrue(numberField(doc, "errorcode") != 0 && !doc.HasMember("valid") && !doc.HasMember("errors"));
			});
			registerTest("PluginResults", "Separate plugin output from validation", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.send("validate", R"({"eventname":"values"})");
				assertTrue(flag(doc, "valid") && !doc.HasMember("total") && !doc.HasMember("items"));
			});
			registerTest("Navigation", "Suppress navigation during validation", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.send("validate", R"({"eventname":"close"})");
				assertTrue(flag(doc, "valid") && !doc.HasMember("actions"));
			});
			registerTest("FormValues", "Validate a submitted control value", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.send("validate", f.form("17"));
				assertTrue(flag(doc, "valid") && f.label() == "17");
			});
			registerTest("FieldArray", "Reject a list as a field value", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.send("validate", f.form("[]"), 400);
				assertTrue(numberField(doc, "errorcode") == LIBMC_ERROR_INVALIDEVENTPARAMETERS && f.label() == "initial");
			});
			registerTest("InvalidSender", "Validate sender syntax before dispatch", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.send("validate", R"({"eventname":"inspect","senderuuid":42})", 400);
				assertTrue(numberField(doc, "errorcode") == LIBMC_ERROR_INVALIDEVENTSENDER);
			});
			registerTest("WrongNameType", "Require a textual event identifier", mandatory, [this]() {
				CRequestFixture f;
				auto doc = f.send("validate", R"({"eventname":true})", 400);
				assertTrue(numberField(doc, "errorcode") == LIBMC_ERROR_EVENTNAMENOTFOUND);
			});
			registerTest("Malformed", "Reject a truncated validation request", mandatory, [this]() {
				CRequestFixture f;
				assertTrue(numberField(f.send("validate", "{", 400), "errorcode") == LIBMC_ERROR_COULDNOTPARSEJSONREQUEST);
			});
			registerTest("Retry", "Clear errors after successful validation", mandatory, [this]() {
				CRequestFixture f;
				auto bad = f.send("validate", R"({"eventname":"reject"})");
				auto good = f.send("validate", R"({"eventname":"inspect"})");
				assertTrue(!flag(bad, "valid") && flag(good, "valid") && !good.HasMember("errors"));
			});
		}
	};

	class CUploadReliabilityTests : public CEnvironmentChecks {
	public:
		std::string getTestGroupName() override { return "UploadReliability"; }

		void registerTests() override
		{
			const auto mandatory = eUnitTestCategory::utMandatoryPass;
			registerTest("Interrupted", "Keep unfinished uploads pending", mandatory, [this]() {
				CUploadFixture f;
				auto id = f.begin();
				f.chunk(id, {1, 2});
				assertTrue(!f.storage->StreamIsReady(id));
			});
			registerTest("Resume", "Resume at a byte offset", mandatory, [this]() {
				CUploadFixture f;
				auto id = f.begin();
				f.chunk(id, {1, 2});
				f.chunk(id, {3, 4}, "2");
				f.finish(id, f.data, "file");
				assertTrue(f.saved(id) == f.data);
			});
			registerTest("OutOfOrder", "Accept offset based reordering", mandatory, [this]() {
				CUploadFixture f;
				auto id = f.begin();
				f.chunk(id, {3, 4}, "2");
				f.chunk(id, {1, 2});
				f.finish(id, f.data, "file");
				assertTrue(f.saved(id) == f.data);
			});
			registerTest("SizeMismatch", "Recover from a wrong chunk size", mandatory, [this]() {
				CUploadFixture f;
				auto id = f.begin();
				auto bad = f.chunk(id, f.data, "0", 400, "3");
				assertTrue(numberField(bad, "errorcode") == LIBMC_ERROR_UPLOADSIZEMISMATCH);
				f.chunk(id, f.data);
				f.finish(id, f.data, "file");
				assertTrue(f.saved(id) == f.data);
			});
			registerTest("SizeSuffix", "Require a complete decimal size", mandatory, [this]() {
				CUploadFixture f;
				auto id = f.begin();
				auto bad = f.chunk(id, f.data, "0", 400, "4bytes");
				assertTrue(numberField(bad, "errorcode") == LIBMC_ERROR_INVALIDFIELDNAME);
			});
			registerTest("OffsetSuffix", "Require a complete decimal offset", mandatory, [this]() {
				CUploadFixture f;
				auto id = f.begin();
				auto bad = f.chunk(id, f.data, "0x", 400);
				assertTrue(numberField(bad, "errorcode") == LIBMC_ERROR_INVALIDFIELDNAME);
			});
			registerTest("MissingData", "Require multipart data", mandatory, [this]() {
				CUploadFixture f;
				auto id = f.begin();
				auto bad = f.request(Request::rtPut, "api/upload/" + id, "", 400);
				assertTrue(numberField(bad, "errorcode") == LIBMC_ERROR_INVALIDFIELDNAME && !f.storage->StreamIsReady(id));
			});
			registerTest("MissingSize", "Require the declared chunk size", mandatory, [this]() {
				CUploadFixture f;
				auto id = f.begin();
				AMC::CAPIFormFields fields;
				fields.addDataField("data", std::make_shared<Bytes>(f.data));
				auto bad = f.request(Request::rtPut, "api/upload/" + id, "", 400, true, fields);
				assertTrue(numberField(bad, "errorcode") == LIBMC_ERROR_INVALIDFIELDNAME);
			});
			registerTest("Overflow", "Bound the chunk offset", mandatory, [this]() {
				CUploadFixture f;
				auto id = f.begin();
				auto bad = f.chunk(id, f.data, "18446744073709551616", 400);
				assertTrue(numberField(bad, "errorcode") == LIBMC_ERROR_INVALIDFIELDNAME && !f.storage->StreamIsReady(id));
			});
			registerTest("PastEnd", "Keep writes within the stream", mandatory, [this]() {
				CUploadFixture f;
				auto id = f.begin();
				auto bad = f.chunk(id, {3, 4}, "3", 400);
				assertTrue(numberField(bad, "errorcode") != 0 && !f.storage->StreamIsReady(id));
				f.chunk(id, f.data);
				f.finish(id, f.data, "file");
				assertTrue(f.saved(id) == f.data);
			});
			registerTest("ZeroSize", "Require a positive file length", mandatory, [this]() {
				CUploadFixture f;
				auto bad = f.request(Request::rtPost, "api/upload",
					R"({"context":"file","name":"zero","mimetype":"application/3mf","size":0})", 400);
				assertTrue(numberField(bad, "errorcode") == LIBMC_ERROR_INVALIDSTREAMSIZE);
			});
			registerTest("BadChecksum", "Reject corrupted data", mandatory, [this]() {
				CUploadFixture f;
				auto id = f.upload(f.data, "file");
				auto bad = f.finish(id, {4, 3, 2, 1}, "file", 400);
				assertTrue(numberField(bad, "errorcode") != 0 && !f.storage->StreamIsReady(id));
			});
			registerTest("RetryContext", "Retry after an unsupported destination", mandatory, [this]() {
				CUploadFixture f;
				auto id = f.upload(f.data, "file");
				f.finish(id, f.data, "unknown", 400);
				assertTrue(!f.storage->StreamIsReady(id));
				f.finish(id, f.data, "file");
				assertTrue(f.saved(id) == f.data);
			});
			registerTest("MissingContext", "Cancel after a missing destination", mandatory, [this]() {
				CUploadFixture f;
				auto id = f.upload(f.data, "file");
				auto body = R"({"streamuuid":")" + id + R"(","sha256":")" + f.checksum() + R"("})";
				auto bad = f.request(Request::rtPost, "api/upload/finish", body, 400);
				assertTrue(numberField(bad, "errorcode") == LIBMC_ERROR_MISSINGUPLOADCONTEXT);
				assertTrue(flag(f.cancel(id), "cancelled"));
			});
			registerTest("NamedFinish", "Complete through a stream URL", mandatory, [this]() {
				CUploadFixture f;
				auto id = f.upload(f.data, "file");
				auto doc = f.request(Request::rtPost, "api/upload/" + id + "/finish", f.completion(id));
				assertTrue(str(doc, "contextuuid") == id && f.saved(id) == f.data);
			});
			registerTest("DifferentIDs", "Reject inconsistent completion identifiers", mandatory, [this]() {
				CUploadFixture f;
				auto a = f.begin();
				auto b = f.upload(f.data, "file");
				auto bad = f.request(Request::rtPost, "api/upload/" + a + "/finish", f.completion(b), 400);
				assertTrue(numberField(bad, "errorcode") == LIBMC_ERROR_INVALIDSTREAMUUID);
				assertTrue(!f.storage->StreamIsReady(a) && !f.storage->StreamIsReady(b));
			});
			registerTest("CancelPartial", "Cancel after the first chunk", mandatory, [this]() {
				CUploadFixture f;
				auto id = f.begin();
				f.chunk(id, {1, 2});
				auto doc = f.cancel(id);
				assertTrue(flag(doc, "cancelled") && !flag(doc, "finished") && str(doc, "streamuuid") == id);
			});
			registerTest("LateCancel", "Preserve completed files", mandatory, [this]() {
				CUploadFixture f;
				auto id = f.upload(f.data, "file");
				f.finish(id, f.data, "file");
				auto doc = f.cancel(id);
				assertTrue(!flag(doc, "cancelled") && flag(doc, "finished") && f.saved(id) == f.data);
			});
			registerTest("AfterCancel", "Stop writes after cancellation", mandatory, [this]() {
				CUploadFixture f;
				auto id = f.begin();
				f.cancel(id);
				f.chunk(id, f.data, "0", 400);
				assertTrue(!f.storage->StreamIsReady(id));
			});
			registerTest("Independent", "Isolate overlapping uploads", mandatory, [this]() {
				CUploadFixture f;
				auto a = f.begin();
				auto b = f.begin();
				f.chunk(a, {1, 2});
				f.chunk(b, {9, 8});
				f.cancel(b);
				f.chunk(a, {3, 4}, "2");
				f.finish(a, f.data, "file");
				assertTrue(f.saved(a) == f.data && !f.storage->StreamIsReady(b));
			});
			registerTest("BlockChecksum", "Complete an upload with a block checksum", mandatory, [this]() {
				CUploadFixture f;
				auto id = f.upload(f.data, "file");
				auto blockSum = Utils::calculateSHA256FromString(f.checksum());
				auto body = R"({"streamuuid":")" + id + R"(","context":"file","sha256block64k":")" + blockSum + R"("})";
				auto doc = f.request(Request::rtPost, "api/upload/finish", body);
				assertTrue(str(doc, "sha256") == f.checksum() && f.saved(id) == f.data);
			});
			registerTest("WholeFilePriority", "Prefer the whole file checksum when both are supplied", mandatory, [this]() {
				CUploadFixture f;
				auto id = f.upload(f.data, "file");
				auto body = f.completion(id);
				body.pop_back();
				body += R"(,"sha256block64k":")" + std::string(64, '0') + R"("})";
				auto doc = f.request(Request::rtPost, "api/upload/finish", body);
				assertTrue(str(doc, "uuid") == id && f.saved(id) == f.data);
			});
		}
	};

	class CAPIDocumentationTests : public CEnvironmentChecks {
	public:
		std::string getTestGroupName() override { return "APIDocumentation"; }

		void registerTests() override
		{
			const auto mandatory = eUnitTestCategory::utMandatoryPass;
			registerTest("Unmodified", "Keep uncustomized documentation byte exact", mandatory, [this]() {
				CDocsFixture f;
				std::string base = "{\n  \"paths\": {}\n}";
				assertTrue(f.patch(base, "") == base);
			});
			registerTest("InvalidBase", "Diagnose malformed default documentation", mandatory, [this]() {
				CDocsFixture f;
				expectError(LIBMC_ERROR_INVALIDDEFAULTOPENAPIJSON, [&]() { f.patch("{", "{}"); });
			});
			registerTest("InvalidCustom", "Reject an array as a custom document", mandatory, [this]() {
				CDocsFixture f;
				expectError(LIBMC_ERROR_INVALIDCUSTOMOPENAPIJSON, [&]() { f.patch("{}", "[]"); });
			});
			registerTest("NewPath", "Add a missing paths section", mandatory, [this]() {
				CDocsFixture f;
				auto doc = parseJSON(f.patch("{}", R"({"paths":{"/jobs":{"get":{}}}})"));
				assertTrue(member(member(member(doc, "paths"), "/jobs"), "get").IsObject());
			});
			registerTest("Sibling", "Extend an existing path", mandatory, [this]() {
				CDocsFixture f;
				auto doc = parseJSON(f.patch(R"({"paths":{"/jobs":{"get":{}}}})", R"({"paths":{"/jobs":{"post":{}}}})"));
				auto& path = field(member(doc, "paths"), "/jobs", rapidjson::kObjectType);
				assertTrue(path.HasMember("get") && path.HasMember("post"));
			});
			registerTest("Override", "Replace an operation summary", mandatory, [this]() {
				CDocsFixture f;
				auto doc = parseJSON(f.patch(R"({"paths":{"/x":{"get":{"summary":"Old","operationId":"read"}}}})",
					R"({"paths":{"/x":{"get":{"summary":"New"}}}})"));
				auto& method = member(member(member(doc, "paths"), "/x"), "get");
				assertTrue(str(method, "summary") == "New" && str(method, "operationId") == "read");
			});
			registerTest("ArrayReplace", "Replace a schema array as a unit", mandatory, [this]() {
				CDocsFixture f;
				auto doc = parseJSON(f.patch(R"({"components":{"schemas":{"Job":{"required":["a","b"]}}}})",
					R"({"components":{"schemas":{"Job":{"required":["c"]}}}})"));
				auto& job = member(member(member(doc, "components"), "schemas"), "Job");
				assertTrue(field(job, "required", rapidjson::kArrayType).Size() == 1 && entry(job, "required") == "c");
			});
			registerTest("CreateSchemas", "Create missing schema containers", mandatory, [this]() {
				CDocsFixture f;
				auto doc = parseJSON(f.patch("{}", R"({"components":{"schemas":{"Part":{"type":"string"}}}})"));
				assertTrue(str(member(member(member(doc, "components"), "schemas"), "Part"), "type") == "string");
			});
			registerTest("RepairPaths", "Replace an incompatible path container", mandatory, [this]() {
				CDocsFixture f;
				auto doc = parseJSON(f.patch(R"({"paths":null})", R"({"paths":{"/x":{}}})"));
				assertTrue(member(member(doc, "paths"), "/x").IsObject());
			});
			registerTest("Metadata", "Protect unrelated document sections", mandatory, [this]() {
				CDocsFixture f;
				auto doc = parseJSON(f.patch(R"({"info":{"title":"Base"}})", R"({"info":{"title":"Other"},"components":{"responses":{}}})"));
				assertTrue(str(member(doc, "info"), "title") == "Base" && !doc.HasMember("components"));
			});
			registerTest("WrongSections", "Ignore wrongly typed extensions", mandatory, [this]() {
				CDocsFixture f;
				auto doc = parseJSON(f.patch(R"({"paths":{"/base":{}}})", R"({"paths":[],"components":{"schemas":[]}})"));
				assertTrue(member(member(doc, "paths"), "/base").IsObject() && !doc.HasMember("components"));
			});
			registerTest("Serve", "Serve the packaged OpenAPI file", mandatory, [this]() {
				CConfiguredAPI f;
				f.context.LoadAPIDocumentation(AMC_TEST_APIDOCS_PACKAGE);
				auto doc = f.request(Request::rtGet, "docs/Amcf_OpenApi.json", "", 200, false);
				assertTrue(str(doc, "openapi").find("3.") == 0 && member(member(member(doc, "paths"), "/version"), "get").IsObject());
			});
			registerTest("Missing", "Report absent documentation files", mandatory, [this]() {
				CConfiguredAPI f;
				f.context.LoadAPIDocumentation(AMC_TEST_APIDOCS_PACKAGE);
				auto doc = f.request(Request::rtGet, "docs/unknown.json", "", 404, false);
				assertTrue(numberField(doc, "errorcode") == LIBMC_ERROR_URLNOTFOUND);
			});
			registerTest("ReadOnly", "Decline writes to documentation", mandatory, [this]() {
				CConfiguredAPI f;
				f.context.LoadAPIDocumentation(AMC_TEST_APIDOCS_PACKAGE);
				auto doc = f.request(Request::rtPost, "docs/amcf_openapi.json", "{}", 404, false);
				assertTrue(numberField(doc, "errorcode") == LIBMC_ERROR_URLNOTFOUND);
			});
		}
	};

	class CAPIIntegrationTests : public CEnvironmentChecks {
	public:
		std::string getTestGroupName() override { return "APIIntegration"; }

		void registerTests() override
		{
			const auto mandatory = eUnitTestCategory::utMandatoryPass;
			registerTest("EchoRecovery", "Recover after an event argument error", mandatory, [this]() {
				CRequestFixture f;
				f.send("ext/echo", "{}", 400);
				auto doc = f.send("ext/echo", R"({"message":"ok"})");
				assertTrue(str(doc, "message") == "ok" && !doc.HasMember("errorcode"));
			});
			registerTest("ResultIsolation", "Isolate successive plugin results", mandatory, [this]() {
				CRequestFixture f;
				auto first = f.send("ext/values");
				auto next = f.send("ext/inspect");
				assertTrue(first.HasMember("items") && !next.HasMember("items") && !next.HasMember("total"));
			});
			registerTest("ValidationDispatch", "Keep validation decisions local to validation", mandatory, [this]() {
				CRequestFixture f;
				auto decision = f.send("validate", R"({"eventname":"reject"})");
				auto event = f.send("ext/reject", "{}", 400);
				assertTrue(!flag(decision, "valid") && numberField(event, "errorcode") != 0 && !event.HasMember("valid"));
			});
			registerTest("FormSnapshot", "Render an accepted edit on the next poll", mandatory, [this]() {
				CRequestFixture f;
				f.send("event", f.form("42"));
				auto doc = f.status();
				assertTrue(str(attrs(child(item(rootModule(doc)))), "value") == "42");
			});
			registerTest("FormPatch", "Publish edits against the previous snapshot", mandatory, [this]() {
				CRequestFixture f;
				auto base = f.revision();
				auto id = f.fieldID();
				f.send("event", f.form("42"));
				auto doc = f.status(base);
				assertTrue(str(member(member(doc, "changed"), id.c_str()), "value") == "42");
			});
			registerTest("RejectedEdit", "Preserve the accepted edit on invalid input", mandatory, [this]() {
				CRequestFixture f;
				f.send("event", f.form("21"));
				f.send("validate", f.form("[]"), 400);
				auto doc = f.status();
				assertTrue(f.label() == "21" && str(attrs(child(item(rootModule(doc)))), "value") == "21");
			});
			registerTest("SessionIsolation", "Keep edits private to a frontend session", mandatory, [this]() {
				CRequestFixture f;
				auto original = f.auth;
				f.send("event", f.form("19"));
				f.auth = f.session();
				assertTrue(f.label() == "initial");
				f.auth = original;
				assertTrue(f.label() == "19");
			});
			registerTest("ClaimVisibility", "Remove only the claimed action", mandatory, [this]() {
				CRequestFixture f;
				auto first = f.enqueue();
				auto second = f.enqueue();
				f.claim(first);
				auto doc = f.status();
				assertTrue(field(doc, "pendingactions", rapidjson::kArrayType).Size() == 1 && str(entry(doc, "pendingactions"), "actionuuid") == second);
			});
			registerTest("PatchActions", "Deliver pending actions with a patch", mandatory, [this]() {
				CRequestFixture f;
				auto base = f.revision();
				auto id = f.enqueue();
				auto doc = f.status(base);
				assertTrue(doc.HasMember("changed") && str(entry(doc, "pendingactions"), "actionuuid") == id);
				f.claim(id);
				assertTrue(field(f.status(base), "pendingactions", rapidjson::kArrayType).Empty());
			});
			registerTest("ParameterChange", "Invalidate a cached row after a machine update", mandatory, [this]() {
				CRequestFixture f(true);
				auto hash = str(f.list(), "definitionhash");
				auto prior = str(f.list(hash, "0"), "valueshash");
				f.parameters->findGroup("job", true)->setParameterValueByName("count", "4");
				auto doc = f.list(hash, "0", prior);
				assertTrue(entry(doc, "values") == "4" && str(doc, "valueshash") != prior);
			});
			registerTest("StreamUpdate", "Update an existing stream subscription", mandatory, [this]() {
				CRequestFixture f;
				auto body = f.scope("home");
				auto ticket = f.send("frontend/streamticket", body);
				auto doc = f.send("frontend/streamscope", body);
				assertTrue(!str(ticket, "ticket").empty() && str(doc, "protocol") == "com.autodesk.machinecontrol.frontend");
			});
			registerTest("FileRestart", "Retrieve a file after reopening storage", mandatory, [this]() {
				CTemporaryDatabase db;
				std::string id;
				{
					CUploadFixture f(db);
					id = f.upload(f.data, "file");
					f.finish(id, f.data, "file");
				}
				CUploadFixture reopened(db);
				assertTrue(reopened.saved(id) == reopened.data);
			});
			registerTest("BuildRestart", "Resolve a build after reopening the server", mandatory, [this]() {
				CTemporaryDatabase db;
				std::string job, stream;
				{
					CConfiguredAPI f(db);
					auto bytes = f.toolpath(2);
					stream = f.upload(bytes, "build");
					job = str(f.finish(stream, bytes, "build"), "contextuuid");
				}
				CConfiguredAPI next(db);
				auto doc = next.request(Request::rtGet, "api/build/" + job);
				assertTrue(numberField(doc, "layercount") == 2 && str(doc, "storagestream") == stream);
			});
			registerTest("UploadRecovery", "Start a new file after an integrity failure", mandatory, [this]() {
				CUploadFixture f;
				auto bad = f.upload(f.data, "file");
				f.finish(bad, {7}, "file", 400);
				auto id = f.upload(f.data, "file");
				f.finish(id, f.data, "file");
				assertTrue(!f.storage->StreamIsReady(bad) && f.saved(id) == f.data);
			});
			registerTest("SetupRecovery", "Retry setup after a restart", mandatory, [this]() {
				CTemporaryDatabase db;
				{
					CSetupFixture first(db);
					first.create(first.details("-bad"), 400);
				}
				CSetupFixture next(db);
				assertTrue(flag(next.info(), "available"));
				assertTrue(flag(next.create(next.details()), "success"));
			});
		}
	};
}

void AMCUnitTest::CUnitTests::registerAPIReliabilityTests()
{
	registerTestGroup(std::make_shared<CExternalEventAPITests>());
	registerTestGroup(std::make_shared<CFirstRunAPITests>());
	registerTestGroup(std::make_shared<CFrontendAPITests>());
	registerTestGroup(std::make_shared<CValidationAPITests>());
	registerTestGroup(std::make_shared<CUploadReliabilityTests>());
	registerTestGroup(std::make_shared<CAPIDocumentationTests>());
	registerTestGroup(std::make_shared<CAPIIntegrationTests>());
}
