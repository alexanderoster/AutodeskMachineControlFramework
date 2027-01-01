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

#include "libmcui_interfaceexception.hpp"
#include "libmcui_eventhandler.hpp"
#include "libmcui_event.hpp"
#include <stdexcept>

using namespace LibMCUI::Impl;

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4250)
#endif

class CTestUIEvent : public virtual CEvent {
private:
	std::string m_Name;

public:
	explicit CTestUIEvent(const std::string& name) : m_Name(name) {}

	void Handle(LibMCEnv::PUIEnvironment environment) override
	{
		auto sender = environment->RetrieveEventSender();
		environment->SetStringResult("sender", sender);
		environment->SetStringResult("senderid", environment->RetrieveEventSenderUUID());
		if (m_Name == "reject")
			throw std::runtime_error(R"(VALIDATIONERROR:{"title":"Required","count":"Positive"})");
		if (m_Name == "plain")
			throw std::runtime_error("VALIDATIONERROR:Required");
		if (m_Name == "arrayerror")
			throw std::runtime_error("VALIDATIONERROR:[]");
		if (m_Name == "broken")
			throw std::runtime_error("VALIDATIONERROR:{");
		if (m_Name == "fail")
			throw std::runtime_error("Dispatch failed");
		if (m_Name == "echo")
			environment->SetStringResult("message", environment->GetExternalEventParameter("message"));
		if (m_Name == "nested") {
			auto input = environment->GetExternalEventParameters();
			environment->SetStringResult("job", input->GetObjectValue("job")->GetValue("name"));
			environment->SetStringResult("first", input->GetArrayValue("items")->GetValue(0));
		}
		if (m_Name == "values") {
			environment->SetIntegerResult("total", 5000000000LL);
			environment->SetBoolResult("enabled", true);
			environment->SetDoubleResult("speed", 0.125);
			auto result = environment->GetExternalEventResults();
			result->AddObjectValue("data")->AddValue("name", "ok");
			auto items = result->AddArrayValue("items");
			items->AddValue("first");
			items->AddObjectValue()->AddValue("unit", "mm");
		}
		if (m_Name == "reserved") {
			auto result = environment->GetExternalEventResults();
			for (auto key : {"protocol", "version", "actions", "contentupdate"})
				result->AddValue(key, "custom");
		}
		if (m_Name == "processpart") {
			auto part = environment->GetUIPropertyAsUUID(sender, "selecteduuid");
			auto signal = environment->PrepareSignal("station", "process");
			signal->SetUUID("part", part);
			signal->Trigger();
			environment->SetStringResult("part", part);
		}
		if (m_Name == "submit")
			environment->SetStringResult("received", environment->GetUIProperty(sender, "value"));
		if (m_Name == "apply") {
			auto value = environment->GetUIProperty(sender, "value");
			environment->SetSessionVariable("label", value);
			environment->SetStringResult("received", value);
		}
		if (m_Name == "open") {
			environment->SetStringResult("message", environment->GetExternalEventParameter("message"));
			environment->ActivateModalDialog("confirm");
		}
		if (m_Name == "close") {
			environment->CloseModalDialog();
			environment->ActivatePage("home");
		}
	}
};

#ifdef _MSC_VER
#pragma warning(pop)
#endif

IEvent* CEventHandler::CreateEvent(const std::string& name, LibMCEnv::PUIEnvironment)
{
	if (name == "inspect" || name == "apply" || name == "open" || name == "close" ||
		name == "echo" || name == "values" || name == "reserved" || name == "reject" || name == "plain" ||
		name == "arrayerror" || name == "broken" || name == "fail" || name == "nested" ||
		name == "processpart" || name == "submit")
		return new CTestUIEvent(name);
	throw ELibMCUIInterfaceException(LIBMCUI_ERROR_INVALIDEVENTNAME, name);
}
