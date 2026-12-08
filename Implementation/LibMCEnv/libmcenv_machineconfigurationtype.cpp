/*++

Copyright (C) 2020 Autodesk Inc.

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

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS 'AS IS' AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL AUTODESK INC. BE LIABLE FOR ANY
DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.


Abstract: This is a stub class definition of CMachineConfigurationType

*/

#include "libmcenv_machineconfigurationtype.hpp"
#include "libmcenv_interfaceexception.hpp"

// Include custom headers here.
#include "libmcenv_machineconfigurationxsd.hpp"
#include "libmcenv_machineconfigurationxsditerator.hpp"
#include "libmcenv_machineconfigurationversion.hpp"
#include "libmcenv_machineconfigurationversioniterator.hpp"
#include "libmcenv_machineconfiguration.hpp"
#include "libmcenv_machineconfigurationasset.hpp"
#include "libmcenv_machineconfigurationassetiterator.hpp"
#include "libmcenv_machineconfigurationleaf.hpp"
#include "libmcenv_scalarfunction.hpp"
#include "libmcenv_enumeration.hpp"
#include "libmcenv_uuidlist.hpp"
#include "libmcenv_xmldocument.hpp"
#include "amc_parametergroup.hpp"
#include "amc_assetdefinition.hpp"
#include "common_utils.hpp"
#include "common_chrono.hpp"

#include <algorithm>
#include <limits>
#include <map>
#include <set>
#include <variant>
#include <vector>

using namespace LibMCEnv::Impl;

// Must match the name length limit of CMachineConfigurationVersion.
#define MACHINECONFIGURATIONTYPE_MAXVERSIONNAMELENGTH 256
// Same nil user that the data model records for default configurations.
#define MACHINECONFIGURATIONTYPE_SYSTEMUSERUUID "00000000-0000-0000-0000-000000000000"

namespace {

	struct SConfigurationParameterMapping {
		std::string m_sStateMachine;
		std::string m_sGroup;
		std::string m_sParameter;
		std::string m_sPath;
		std::string m_sDescription;
		std::string m_sDefaultValue;
		AMC::eParameterDataType m_DataType;
		AMC::PParameterGroup m_pGroup;
		AMC::PScalarFunctionDefinition m_pScalarFunctionDefinition;
		AMC::PAssetDefinition m_pAssetDefinition;
		AMC::PEnumDefinition m_pEnumDefinition;
		AMC::PUUIDListDefinition m_pUUIDListDefinition;
	};

	std::vector<std::string> splitConfigurationPath(const std::string& sPath)
	{
		std::vector<std::string> segments;
		size_t nStart = 0;
		while (nStart <= sPath.length()) {
			auto nSeparator = sPath.find('/', nStart);
			auto sSegment = (nSeparator == std::string::npos) ? sPath.substr(nStart) : sPath.substr(nStart, nSeparator - nStart);
			if (sSegment.empty() || !AMC::CXMLDocumentNodeInstance::checkXMLNodeName(sSegment))
				throw ELibMCEnvInterfaceException(LIBMCENV_ERROR_INVALIDPARAM, "invalid machine configuration path: " + sPath);
			segments.push_back(sSegment);
			if (nSeparator == std::string::npos)
				break;
			nStart = nSeparator + 1;
		}
		return segments;
	}

	std::vector<SConfigurationParameterMapping> collectConfigurationParameterMappings(AMC::PStateMachineData pStateMachineData, const std::string& sSchema)
	{
		if (pStateMachineData.get() == nullptr)
			throw ELibMCEnvInterfaceException(LIBMCENV_ERROR_INVALIDPARAM, "machine configuration parameter synchronization is not available in this environment");

		std::vector<SConfigurationParameterMapping> mappings;
		std::map<std::string, std::string> pathOwners;

		for (auto& handlerEntry : pStateMachineData->getParameterHandlers()) {
			auto pHandler = handlerEntry.second;
			for (uint32_t nGroupIndex = 0; nGroupIndex < pHandler->getGroupCount(); nGroupIndex++) {
				auto pGroup = pHandler->getGroup(nGroupIndex);
				for (uint32_t nParameterIndex = 0; nParameterIndex < pGroup->getParameterCount(); nParameterIndex++) {
					std::string sParameterName, sDescription, sDefaultValue;
					pGroup->getParameterInfo(nParameterIndex, sParameterName, sDescription, sDefaultValue);

					std::string sMappingSchema, sMappingPath;
					if (!pGroup->getParameterConfigurationMapping(sParameterName, sMappingSchema, sMappingPath) || (sMappingSchema != sSchema))
						continue;

					splitConfigurationPath(sMappingPath);

					std::string sOwner = handlerEntry.first + "." + pGroup->getName() + "." + sParameterName;
					auto iOwner = pathOwners.find(sMappingPath);
					if (iOwner != pathOwners.end())
						throw ELibMCEnvInterfaceException(LIBMCENV_ERROR_INVALIDPARAM, "duplicate machine configuration path " + sSchema + "/" + sMappingPath + " mapped by " + iOwner->second + " and " + sOwner);
					pathOwners.insert(std::make_pair(sMappingPath, sOwner));

					SConfigurationParameterMapping mapping;
					mapping.m_sStateMachine = handlerEntry.first;
					mapping.m_sGroup = pGroup->getName();
					mapping.m_sParameter = sParameterName;
					mapping.m_sPath = sMappingPath;
					mapping.m_sDescription = sDescription;
					mapping.m_sDefaultValue = sDefaultValue;
					mapping.m_DataType = pGroup->getParameterDataTypeByName(sParameterName);
					mapping.m_pGroup = pGroup;
					mapping.m_pScalarFunctionDefinition = pGroup->getScalarFunctionDefinitionByName(sParameterName);
					mapping.m_pAssetDefinition = pGroup->getAssetDefinitionByName(sParameterName);
					mapping.m_pEnumDefinition = pGroup->getEnumDefinitionByName(sParameterName);
					mapping.m_pUUIDListDefinition = pGroup->getUUIDListDefinitionByName(sParameterName);
					mappings.push_back(mapping);
				}
			}
		}

		if (mappings.empty())
			throw ELibMCEnvInterfaceException(LIBMCENV_ERROR_INVALIDPARAM, "no state-machine parameters are mapped to machine configuration schema " + sSchema);

		for (auto& left : mappings) {
			for (auto& right : mappings) {
				if ((left.m_sPath.length() < right.m_sPath.length()) &&
					(right.m_sPath.compare(0, left.m_sPath.length(), left.m_sPath) == 0) &&
					(right.m_sPath[left.m_sPath.length()] == '/'))
					throw ELibMCEnvInterfaceException(LIBMCENV_ERROR_INVALIDPARAM, "machine configuration path may not be both a value and a parent path: " + left.m_sPath);
			}
		}

		return mappings;
	}

	size_t getXSDElementOrder(const std::string& sXSDString, const std::string& sElementName)
	{
		auto nDoubleQuoted = sXSDString.find("name=\"" + sElementName + "\"");
		auto nSingleQuoted = sXSDString.find("name='" + sElementName + "'");
		return (std::min)(nDoubleQuoted, nSingleQuoted);
	}

	void sortMappingsByXSDOrder(std::vector<SConfigurationParameterMapping>& mappings, const std::string& sXSDString)
	{
		std::stable_sort(mappings.begin(), mappings.end(), [&sXSDString](const SConfigurationParameterMapping& left, const SConfigurationParameterMapping& right) {
			auto leftSegments = splitConfigurationPath(left.m_sPath);
			auto rightSegments = splitConfigurationPath(right.m_sPath);
			auto nCommonCount = (std::min)(leftSegments.size(), rightSegments.size());
			for (size_t nIndex = 0; nIndex < nCommonCount; nIndex++) {
				if (leftSegments[nIndex] == rightSegments[nIndex])
					continue;
				auto nLeftOrder = getXSDElementOrder(sXSDString, leftSegments[nIndex]);
				auto nRightOrder = getXSDElementOrder(sXSDString, rightSegments[nIndex]);
				if (nLeftOrder != nRightOrder)
					return nLeftOrder < nRightOrder;
				return leftSegments[nIndex] < rightSegments[nIndex];
			}
			return leftSegments.size() < rightSegments.size();
		});
	}

	// Paths found in valueOverrides take the stored value instead of the state-machine parameter default.
	// Scalar function values are scalar function JSON, asset values are asset UUIDs that must exist in pDataType.
	std::string buildConfigurationFromParameterDefaults(AMC::PStateMachineData pStateMachineData, const std::string& sSchema, const std::string& sTypeName, const std::string& sXSDString, uint32_t nXSDVersion, const std::map<std::string, std::string>& valueOverrides = {}, LibMCData::PMachineConfigurationType pDataType = nullptr)
	{
		auto mappings = collectConfigurationParameterMappings(pStateMachineData, sSchema);
		sortMappingsByXSDOrder(mappings, sXSDString);

		auto pDocument = std::make_shared<AMC::CXMLDocumentInstance>();
		pDocument->createEmptyDocument("Configuration", sSchema);
		auto pNameSpace = pDocument->GetDefaultNamespace();
		auto pRoot = pDocument->GetRootNode();
		pRoot->AddAttribute(pNameSpace, "Version", std::to_string(nXSDVersion) + ".0");
		pRoot->AddAttribute(pNameSpace, "TypeName", sTypeName);

		for (auto& mapping : mappings) {
			auto pNode = pRoot;
			for (auto& sSegment : splitConfigurationPath(mapping.m_sPath)) {
				auto pChild = pNode->FindChild(pNameSpace.get(), sSegment, false);
				if (pChild.get() == nullptr)
					pChild = pNode->AddChild(pNameSpace, sSegment);
				pNode = pChild;
			}
			auto iOverride = valueOverrides.find(mapping.m_sPath);
			std::string sValue = (iOverride != valueOverrides.end()) ? iOverride->second : mapping.m_sDefaultValue;

			switch (mapping.m_DataType) {
			case AMC::eParameterDataType::ScalarFunction: {
				std::vector<AMC::sScalarFunctionPoint> points;
				CScalarFunction::translateScalarFunctionErrors([&]() {
					points = AMC::CScalarFunction::parseJSON(sValue);
					if (mapping.m_pScalarFunctionDefinition.get() != nullptr)
						mapping.m_pScalarFunctionDefinition->validatePoints(points);
				});
				std::string sXUnit = (mapping.m_pScalarFunctionDefinition.get() != nullptr) ? mapping.m_pScalarFunctionDefinition->getXUnit() : "";
				std::string sYUnit = (mapping.m_pScalarFunctionDefinition.get() != nullptr) ? mapping.m_pScalarFunctionDefinition->getYUnit() : "";
				CMachineConfigurationLeaf::writeScalarFunction(pDocument.get(), pNode.get(), points, sXUnit, sYUnit);
				break;
			}

			case AMC::eParameterDataType::Asset: {
				LibMCData::PMachineConfigurationAsset pAsset;
				if (AMCCommon::CUtils::stringIsNonEmptyUUIDString(sValue)) {
					if (pDataType.get() == nullptr)
						throw ELibMCEnvInterfaceException(LIBMCENV_ERROR_INVALIDPARAM, "asset references require a machine configuration type");
					pAsset = pDataType->FindAssetByUUID(AMCCommon::CUtils::normalizeUUIDString(sValue));
					if (pAsset.get() == nullptr)
						throw ELibMCEnvInterfaceException(LIBMCENV_ERROR_MACHINECONFIGURATIONASSETNOTFOUND, mapping.m_sPath + ": " + sValue);
				}
				CMachineConfigurationLeaf::writeAssetReference(pDocument.get(), pNode.get(), pAsset);
				break;
			}

			case AMC::eParameterDataType::UUIDList: {
				AMC::PUUIDList pUUIDList;
				CUUIDList::translateUUIDListErrors([&]() {
					pUUIDList = AMC::CUUIDList::makeFromJSON(sValue, mapping.m_pUUIDListDefinition.get());
				});
				CMachineConfigurationLeaf::writeUUIDList(pDocument.get(), pNode.get(), pUUIDList->getItems());
				break;
			}

			case AMC::eParameterDataType::Enum:
				if (mapping.m_pEnumDefinition.get() != nullptr) {
					CEnumeration::translateEnumErrors([&]() {
						mapping.m_pEnumDefinition->checkSelectableValue(sValue);
					});
				}
				pNode->AddAttribute(pNameSpace, "value", sValue);
				break;

			default:
				pNode->AddAttribute(pNameSpace, "value", sValue);
			}

			if (!mapping.m_sDescription.empty())
				pNode->AddAttribute(pNameSpace, "description", mapping.m_sDescription);
		}

		return pDocument->SaveToString(true);
	}

	using TConfigurationValue = std::variant<std::string, int64_t, double, bool>;

	struct SValidatedConfigurationValue {
		SConfigurationParameterMapping m_Mapping;
		TConfigurationValue m_Value;
	};

	TConfigurationValue readConfigurationValue(CMachineConfiguration& configuration, const SConfigurationParameterMapping& mapping)
	{
		switch (mapping.m_DataType) {
		case AMC::eParameterDataType::String:
			return configuration.GetStringParameter(mapping.m_sPath);
		case AMC::eParameterDataType::UUID:
			return AMCCommon::CUtils::normalizeUUIDString(configuration.GetStringParameter(mapping.m_sPath));
		case AMC::eParameterDataType::Integer:
			return configuration.GetIntegerParameter(mapping.m_sPath, (std::numeric_limits<int64_t>::min)(), (std::numeric_limits<int64_t>::max)());
		case AMC::eParameterDataType::Double:
			return configuration.GetDoubleParameter(mapping.m_sPath, -(std::numeric_limits<double>::max)(), (std::numeric_limits<double>::max)());
		case AMC::eParameterDataType::Bool:
			return configuration.GetBoolParameter(mapping.m_sPath);
		case AMC::eParameterDataType::ScalarFunction:
			return configuration.readScalarFunction(mapping.m_sPath, mapping.m_pScalarFunctionDefinition)->toJSON();
		case AMC::eParameterDataType::Asset:
			return configuration.readAssetUUID(mapping.m_sPath, mapping.m_pAssetDefinition);
		case AMC::eParameterDataType::Enum: {
			// Retired keys are read as their replacement.
			std::string sStoredValue = configuration.GetStringParameter(mapping.m_sPath);
			if (mapping.m_pEnumDefinition.get() == nullptr)
				return sStoredValue;
			std::string sResolvedValue;
			CEnumeration::translateEnumErrors([&]() {
				sResolvedValue = mapping.m_pEnumDefinition->resolveValue(sStoredValue);
			});
			return sResolvedValue;
		}
		case AMC::eParameterDataType::UUIDList:
			return configuration.readUUIDList(mapping.m_sPath, mapping.m_pUUIDListDefinition)->toJSON();
		default:
			throw ELibMCEnvInterfaceException(LIBMCENV_ERROR_INVALIDPARAM, "unsupported runtime parameter type");
		}
	}

	bool configurationHasLeaf(CMachineConfiguration& configuration, const SConfigurationParameterMapping& mapping)
	{
		switch (mapping.m_DataType) {
		case AMC::eParameterDataType::ScalarFunction:
		case AMC::eParameterDataType::Asset:
		case AMC::eParameterDataType::UUIDList:
			return configuration.hasLeafNode(mapping.m_sPath);
		default:
			return configuration.HasParameter(mapping.m_sPath);
		}
	}

	// Returns the value in the string form used by buildConfigurationFromParameterDefaults.
	std::string readConfigurationValueAsString(CMachineConfiguration& configuration, const SConfigurationParameterMapping& mapping)
	{
		auto value = readConfigurationValue(configuration, mapping);
		switch (mapping.m_DataType) {
		case AMC::eParameterDataType::ScalarFunction:
		case AMC::eParameterDataType::Asset:
		case AMC::eParameterDataType::Enum:
		case AMC::eParameterDataType::UUIDList:
			return std::get<std::string>(value);
		default:
			return configuration.GetStringParameter(mapping.m_sPath);
		}
	}

	struct SConfigurationMigration {
		std::map<std::string, std::string> m_StoredValues;
		std::vector<std::string> m_AddedPaths;
		std::vector<std::string> m_ResetPaths;
	};

	// Keeps every stored value that is still valid for its mapped parameter. Paths missing in the base version
	// are added with the parameter default, and stored values that no longer parse (e.g. after a type change)
	// are reset to the parameter default.
	SConfigurationMigration collectMigratedValues(CMachineConfiguration& baseConfiguration, const std::vector<SConfigurationParameterMapping>& mappings)
	{
		SConfigurationMigration migration;
		for (auto& mapping : mappings) {
			if (!configurationHasLeaf(baseConfiguration, mapping)) {
				migration.m_AddedPaths.push_back(mapping.m_sPath);
				continue;
			}

			try {
				migration.m_StoredValues.insert(std::make_pair(mapping.m_sPath, readConfigurationValueAsString(baseConfiguration, mapping)));
			}
			catch (std::exception&) {
				migration.m_ResetPaths.push_back(mapping.m_sPath);
			}
		}
		return migration;
	}

	std::string joinPaths(const std::vector<std::string>& paths)
	{
		std::string sResult;
		for (auto& sPath : paths) {
			if (!sResult.empty())
				sResult += ", ";
			sResult += sPath;
		}
		return sResult;
	}

	std::string buildMigrationVersionName(uint32_t nFromXSDVersion, uint32_t nToXSDVersion, const SConfigurationMigration& migration)
	{
		std::string sName = "Migrated from schema v" + std::to_string(nFromXSDVersion) + " to v" + std::to_string(nToXSDVersion);

		std::string sDetails;
		if (!migration.m_AddedPaths.empty())
			sDetails = "added " + joinPaths(migration.m_AddedPaths);
		if (!migration.m_ResetPaths.empty())
			sDetails += (sDetails.empty() ? "" : "; ") + std::string("reset invalid ") + joinPaths(migration.m_ResetPaths);

		if (sDetails.empty())
			return sName;

		std::string sFullName = sName + " (" + sDetails + ")";
		if (sFullName.length() <= MACHINECONFIGURATIONTYPE_MAXVERSIONNAMELENGTH)
			return sFullName;

		return sName + " (added " + std::to_string(migration.m_AddedPaths.size()) + ", reset invalid " + std::to_string(migration.m_ResetPaths.size()) + ")";
	}

}

/*************************************************************************************************************************
 Class definition of CMachineConfigurationType 
**************************************************************************************************************************/
CMachineConfigurationType::CMachineConfigurationType(LibMCData::PMachineConfigurationType pMachineConfigurationType, AMC::PStateMachineData pStateMachineData, LibMCData::PDataModel pDataModel, AMC::PResourcePackage pResourcePackage)
	: m_pMachineConfigurationType (pMachineConfigurationType), m_pStateMachineData (pStateMachineData), m_pDataModel (pDataModel), m_pResourcePackage (pResourcePackage)
{
	if (pMachineConfigurationType.get() == nullptr)
		throw ELibMCEnvInterfaceException(LIBMCENV_ERROR_INVALIDPARAM);	
}

CMachineConfigurationType::~CMachineConfigurationType()
{
}

std::string CMachineConfigurationType::GetUUID()
{
	return m_pMachineConfigurationType->GetUUID();
}

std::string CMachineConfigurationType::GetName()
{
	return m_pMachineConfigurationType->GetName();
}

std::string CMachineConfigurationType::GetSchemaType()
{
	return m_pMachineConfigurationType->GetSchemaType();
}

std::string CMachineConfigurationType::GetTimestamp()
{
	return m_pMachineConfigurationType->GetTimestamp();
}

IMachineConfigurationXSD* CMachineConfigurationType::GetLatestXSD()
{
	auto pConfigurationXSD = m_pMachineConfigurationType->GetLatestXSD();

	if (pConfigurationXSD.get() == nullptr)
		return nullptr;

	return new CMachineConfigurationXSD(pConfigurationXSD);
}

IMachineConfigurationXSDIterator* CMachineConfigurationType::ListXSDVersions()
{
	auto pIterator = m_pMachineConfigurationType->ListXSDVersions();

	if (pIterator.get() == nullptr)
		return nullptr;

	return new CMachineConfigurationXSDIterator(pIterator);	
}

LibMCEnv_uint32 CMachineConfigurationType::GetLatestXSDNumericVersion()
{
	return m_pMachineConfigurationType->GetLatestXSDNumericVersion();
}

IMachineConfigurationXSD* CMachineConfigurationType::RegisterNewXSD(const std::string& sXSDString, const LibMCEnv_uint32 nXSDVersion)
{
	auto pConfigurationXSD = m_pMachineConfigurationType->RegisterNewXSD(sXSDString, nXSDVersion);

	if (pConfigurationXSD.get() == nullptr)
		return nullptr;

	return new CMachineConfigurationXSD(pConfigurationXSD);
}

IMachineConfigurationXSD* CMachineConfigurationType::RegisterXSDFromResource(const std::string& sXSDResourceName, const std::string& sDefaultXMLResourceName, const LibMCEnv_uint32 nXSDVersion, const bool bFailIfExisting)
{

	throw ELibMCEnvInterfaceException(LIBMCENV_ERROR_NOTIMPLEMENTED, "RegisterXSDFromResource not implemented yet");

}

IMachineConfigurationVersion* CMachineConfigurationType::CreateDefaultConfiguration(const std::string & sXSDUUID, const std::string & sDefaultXML, const std::string & sTimeStampUTC)
{
	auto assetLeaves = CMachineConfigurationLeaf::collectAndValidateAssetLeaves(m_pMachineConfigurationType, sDefaultXML);

	auto pDefaultConfiguration = m_pMachineConfigurationType->CreateDefaultConfiguration(sXSDUUID, sDefaultXML, sTimeStampUTC);

	if (pDefaultConfiguration.get() == nullptr)
		return nullptr;

	CMachineConfigurationLeaf::recordAssetReferences(pDefaultConfiguration, assetLeaves);

	return new CMachineConfigurationVersion(pDefaultConfiguration);
}

IMachineConfigurationXSD* CMachineConfigurationType::FindXSDByNumericVersion(const LibMCEnv_uint32 nXSDVersion)
{
	auto pXSD = m_pMachineConfigurationType->FindXSDByNumericVersion(nXSDVersion);

	if (pXSD.get() == nullptr)
		return nullptr;

	return new CMachineConfigurationXSD(pXSD);	
}

IMachineConfigurationXSD* CMachineConfigurationType::FindXSDByUUID(const std::string& sXSDUUID)
{
	auto pXSD = m_pMachineConfigurationType->FindXSDByUUID(sXSDUUID);

	if (pXSD.get() == nullptr)
		return nullptr;

	return new CMachineConfigurationXSD(pXSD);
}

IMachineConfigurationVersionIterator* CMachineConfigurationType::ListAllConfigurationVersions()
{
	auto pIterator = m_pMachineConfigurationType->ListAllConfigurationVersions();

	if (pIterator.get() == nullptr)
		return nullptr;

	return new CMachineConfigurationVersionIterator(pIterator);
}

IMachineConfigurationVersionIterator* CMachineConfigurationType::ListConfigurationVersionsForXSD(const std::string& sXSDUUID)
{
	auto pIterator = m_pMachineConfigurationType->ListConfigurationVersionsForXSD(sXSDUUID);
	
	if (pIterator.get() == nullptr)
		return nullptr;

	return new CMachineConfigurationVersionIterator(pIterator);
}

IMachineConfigurationVersion* CMachineConfigurationType::FindConfigurationVersionByUUID(const std::string& sVersionUUID)
{
	auto pConfiguration = m_pMachineConfigurationType->FindConfigurationVersionByUUID(sVersionUUID);

	if (pConfiguration.get() == nullptr)
		return nullptr;

	return new CMachineConfigurationVersion(pConfiguration);
}

IMachineConfigurationVersion* CMachineConfigurationType::GetActiveConfigurationVersion()
{
	auto pMachineConfigurationVersion = m_pMachineConfigurationType->GetActiveConfigurationVersion();

	if (pMachineConfigurationVersion.get() == nullptr)
		return nullptr;

	return new CMachineConfigurationVersion(pMachineConfigurationVersion);
}

IMachineConfigurationVersion* CMachineConfigurationType::GetLatestConfigurationVersion()
{
	auto pLatestConfiguration = m_pMachineConfigurationType->GetLatestConfigurationVersion();

	if (pLatestConfiguration == nullptr)
		return nullptr;

	return new CMachineConfigurationVersion(pLatestConfiguration);
}

void CMachineConfigurationType::SetActiveConfigurationVersion(const std::string& sVersionUUID)
{
	m_pMachineConfigurationType->SetActiveConfigurationVersion(sVersionUUID);
}

LibMCEnv::Impl::IXMLDocument* CMachineConfigurationType::GetActiveConfigurationXML()
{
	auto pMachineConfigurationVersion = m_pMachineConfigurationType->GetActiveConfigurationVersion();

	if (pMachineConfigurationVersion.get() == nullptr)
		throw ELibMCEnvInterfaceException(LIBMCENV_ERROR_NOCONFIGURATIONVERSIONACTIVE, "no active configuration version for configuration type: " + GetName());

	std::string sXMLString = pMachineConfigurationVersion->GetConfigurationXMLString();

	auto pXMLDocumentInstance = std::make_shared<AMC::CXMLDocumentInstance>();
	pXMLDocumentInstance->parseXMLString(sXMLString);

	return new CXMLDocument(pXMLDocumentInstance);

}

LibMCEnv::Impl::IXMLDocument* CMachineConfigurationType::GetLatestConfigurationXML()
{
	auto pMachineConfigurationVersion = m_pMachineConfigurationType->GetLatestConfigurationVersion();

	if (pMachineConfigurationVersion.get() == nullptr)
		throw ELibMCEnvInterfaceException(LIBMCENV_ERROR_NOCONFIGURATIONVERSIONFOUND, "no configuration version for configuration type: " + GetName());

	std::string sXMLString = pMachineConfigurationVersion->GetConfigurationXMLString();

	auto pXMLDocumentInstance = std::make_shared<AMC::CXMLDocumentInstance>();
	pXMLDocumentInstance->parseXMLString(sXMLString);

	return new CXMLDocument(pXMLDocumentInstance);

}

IMachineConfiguration* CMachineConfigurationType::GetActiveConfiguration()
{
	auto pActiveVersion = m_pMachineConfigurationType->GetActiveConfigurationVersion();

	if (pActiveVersion.get() == nullptr)
		throw ELibMCEnvInterfaceException(LIBMCENV_ERROR_NOCONFIGURATIONVERSIONACTIVE, "no active configuration version for configuration type: " + GetName());

	return new CMachineConfiguration(m_pMachineConfigurationType, pActiveVersion, m_pDataModel, m_pStateMachineData);
}

IMachineConfiguration* CMachineConfigurationType::EnsureActiveConfiguration()
{
	auto pActiveVersion = m_pMachineConfigurationType->GetActiveConfigurationVersion();

	if (pActiveVersion.get() == nullptr) {
		// No active version yet: activate the latest one if any exists.
		auto pLatestVersion = m_pMachineConfigurationType->GetLatestConfigurationVersion();
		if (pLatestVersion.get() == nullptr)
			throw ELibMCEnvInterfaceException(LIBMCENV_ERROR_NOCONFIGURATIONVERSIONFOUND, "no configuration version for configuration type: " + GetName());

		m_pMachineConfigurationType->SetActiveConfigurationVersion(pLatestVersion->GetVersionUUID());
		pActiveVersion = pLatestVersion;
	}

	return new CMachineConfiguration(m_pMachineConfigurationType, pActiveVersion, m_pDataModel, m_pStateMachineData);
}

IMachineConfigurationXSD* CMachineConfigurationType::EnsureXSDVersion(const std::string& sXSDString, const LibMCEnv_uint32 nXSDVersion, const std::string& sDefaultXML)
{
	auto nLatestXSDVersion = m_pMachineConfigurationType->GetLatestXSDNumericVersion();

	// Only register if the given version is newer than the latest registered XSD.
	if (nLatestXSDVersion >= nXSDVersion)
		return nullptr;

	auto assetLeaves = CMachineConfigurationLeaf::collectAndValidateAssetLeaves(m_pMachineConfigurationType, sDefaultXML);

	auto pXSD = m_pMachineConfigurationType->RegisterNewXSD(sXSDString, nXSDVersion);
	if (pXSD.get() == nullptr)
		return nullptr;

	auto pDefaultVersion = m_pMachineConfigurationType->CreateDefaultConfiguration(pXSD->GetUUID(), sDefaultXML, pXSD->GetTimestamp());
	CMachineConfigurationLeaf::recordAssetReferences(pDefaultVersion, assetLeaves);

	return new CMachineConfigurationXSD(pXSD);
}

std::map<std::string, std::string> CMachineConfigurationType::resolveDefaultAssetValues()
{
	std::map<std::string, std::string> defaultValues;

	for (auto& mapping : collectConfigurationParameterMappings(m_pStateMachineData, GetSchemaType())) {
		if (mapping.m_DataType != AMC::eParameterDataType::Asset)
			continue;

		std::string sAssetUUID = AMCCommon::CUtils::createEmptyUUID();
		auto pAssetDefinition = mapping.m_pAssetDefinition;
		if ((pAssetDefinition.get() != nullptr) && (!pAssetDefinition->getDefaultResource().empty()))
			sAssetUUID = importAssetFromResourceInternal(pAssetDefinition->getAssetClass(), pAssetDefinition->getDefaultResource())->GetUUID();

		defaultValues.insert(std::make_pair(mapping.m_sPath, sAssetUUID));
	}

	return defaultValues;
}

void CMachineConfigurationType::recordAssetReferencesOfVersion(LibMCData::PMachineConfigurationVersion pVersion)
{
	if (pVersion.get() == nullptr)
		return;

	auto assetLeaves = CMachineConfigurationLeaf::collectAndValidateAssetLeaves(m_pMachineConfigurationType, pVersion->GetConfigurationXMLString());
	CMachineConfigurationLeaf::recordAssetReferences(pVersion, assetLeaves);
}

IMachineConfigurationXSD* CMachineConfigurationType::EnsureXSDVersionFromParameterDefaults(const std::string& sXSDString, const LibMCEnv_uint32 nXSDVersion)
{
	auto nLatestXSDVersion = m_pMachineConfigurationType->GetLatestXSDNumericVersion();
	if (nLatestXSDVersion >= nXSDVersion)
		return nullptr;

	std::string sSchema = GetSchemaType();
	std::string sTypeName = GetName();
	auto defaultValues = resolveDefaultAssetValues();
	auto sDefaultXML = buildConfigurationFromParameterDefaults(m_pStateMachineData, sSchema, sTypeName, sXSDString, nXSDVersion, defaultValues, m_pMachineConfigurationType);

	// An existing machine carries its configuration over to the new XSD, so that mapping additional
	// parameters does not invalidate the active configuration.
	auto pBaseVersion = m_pMachineConfigurationType->GetActiveConfigurationVersion();
	if (pBaseVersion.get() == nullptr)
		pBaseVersion = m_pMachineConfigurationType->GetLatestConfigurationVersion();

	std::string sMigratedXML;
	std::string sMigratedName;
	if (pBaseVersion.get() != nullptr) {
		auto pBaseXSD = m_pMachineConfigurationType->FindXSDByUUID(pBaseVersion->GetXSDUUID());
		CMachineConfiguration baseConfiguration(m_pMachineConfigurationType, pBaseVersion, m_pDataModel, m_pStateMachineData);
		auto migration = collectMigratedValues(baseConfiguration, collectConfigurationParameterMappings(m_pStateMachineData, sSchema));

		auto migratedValues = defaultValues;
		for (auto& storedValue : migration.m_StoredValues)
			migratedValues[storedValue.first] = storedValue.second;

		sMigratedXML = buildConfigurationFromParameterDefaults(m_pStateMachineData, sSchema, sTypeName, sXSDString, nXSDVersion, migratedValues, m_pMachineConfigurationType);
		sMigratedName = buildMigrationVersionName(pBaseXSD->GetXSDVersion(), nXSDVersion, migration);
	}

	auto pXSD = m_pMachineConfigurationType->RegisterNewXSD(sXSDString, nXSDVersion);
	if (pXSD.get() == nullptr)
		return nullptr;

	auto pDefaultVersion = m_pMachineConfigurationType->CreateDefaultConfiguration(pXSD->GetUUID(), sDefaultXML, pXSD->GetTimestamp());
	recordAssetReferencesOfVersion(pDefaultVersion);

	if (pBaseVersion.get() != nullptr) {
		auto pMigratedVersion = pBaseVersion->MigrateToNewXSD(pXSD, sMigratedXML, MACHINECONFIGURATIONTYPE_SYSTEMUSERUUID, sMigratedName);
		recordAssetReferencesOfVersion(pMigratedVersion);
		m_pMachineConfigurationType->SetActiveConfigurationVersion(pMigratedVersion->GetVersionUUID());
	}

	return new CMachineConfigurationXSD(pXSD);
}

LibMCEnv_uint32 CMachineConfigurationType::SynchronizeParameters()
{
	auto mappings = collectConfigurationParameterMappings(m_pStateMachineData, GetSchemaType());
	auto pActiveVersion = m_pMachineConfigurationType->GetActiveConfigurationVersion();
	if (pActiveVersion.get() == nullptr) {
		pActiveVersion = m_pMachineConfigurationType->GetLatestConfigurationVersion();
		if (pActiveVersion.get() == nullptr)
			throw ELibMCEnvInterfaceException(LIBMCENV_ERROR_NOCONFIGURATIONVERSIONFOUND, "no configuration version for configuration type: " + GetName());
		m_pMachineConfigurationType->SetActiveConfigurationVersion(pActiveVersion->GetVersionUUID());
	}

	CMachineConfiguration configuration(m_pMachineConfigurationType, pActiveVersion, m_pDataModel, m_pStateMachineData);
	std::vector<SValidatedConfigurationValue> values;
	values.reserve(mappings.size());

	for (auto& mapping : mappings) {
		std::string sTarget = mapping.m_sStateMachine + "." + mapping.m_sGroup + "." + mapping.m_sParameter;
		if (!configurationHasLeaf(configuration, mapping))
			throw ELibMCEnvInterfaceException(LIBMCENV_ERROR_INVALIDPARAM, "active configuration version " + pActiveVersion->GetVersionUUID() + " of " + GetSchemaType() + " has no value for " + mapping.m_sPath + " mapped by " + sTarget + ". Increase the XSD version passed to EnsureXSDVersionFromParameterDefaults so the active configuration is migrated.");

		SValidatedConfigurationValue value;
		value.m_Mapping = mapping;
		try {
			value.m_Value = readConfigurationValue(configuration, mapping);
		}
		catch (std::exception& e) {
			throw ELibMCEnvInterfaceException(LIBMCENV_ERROR_INVALIDPARAM, "could not synchronize " + GetSchemaType() + "/" + mapping.m_sPath + " to " + sTarget + ": " + e.what());
		}
		values.push_back(value);
	}

	for (auto& value : values) {
		auto& mapping = value.m_Mapping;
		if ((mapping.m_DataType != AMC::eParameterDataType::Enum) || (mapping.m_pEnumDefinition.get() == nullptr) || (m_pStateMachineData.get() == nullptr))
			continue;

		std::string sStoredValue = configuration.GetStringParameter(mapping.m_sPath);
		std::string sResolvedValue = std::get<std::string>(value.m_Value);
		if (sStoredValue != sResolvedValue)
			m_pStateMachineData->reportWarning(GetSchemaType() + "/" + mapping.m_sPath + ": retired option " + sStoredValue + " is read as " + sResolvedValue);
		else if (mapping.m_pEnumDefinition->getOptionStatus(sResolvedValue) == AMC::eEnumOptionStatus::Deprecated)
			m_pStateMachineData->reportWarning(GetSchemaType() + "/" + mapping.m_sPath + ": option " + sResolvedValue + " is deprecated");
	}

	for (auto& value : values) {
		auto& mapping = value.m_Mapping;
		switch (mapping.m_DataType) {
		case AMC::eParameterDataType::String:
		case AMC::eParameterDataType::UUID:
		case AMC::eParameterDataType::ScalarFunction:
		case AMC::eParameterDataType::Asset:
		case AMC::eParameterDataType::Enum:
		case AMC::eParameterDataType::UUIDList:
			mapping.m_pGroup->setParameterValueByName(mapping.m_sParameter, std::get<std::string>(value.m_Value));
			break;
		case AMC::eParameterDataType::Integer:
			mapping.m_pGroup->setIntParameterValueByName(mapping.m_sParameter, std::get<int64_t>(value.m_Value));
			break;
		case AMC::eParameterDataType::Double:
			mapping.m_pGroup->setDoubleParameterValueByName(mapping.m_sParameter, std::get<double>(value.m_Value));
			break;
		case AMC::eParameterDataType::Bool:
			mapping.m_pGroup->setBoolParameterValueByName(mapping.m_sParameter, std::get<bool>(value.m_Value));
			break;
		default:
			throw ELibMCEnvInterfaceException(LIBMCENV_ERROR_INVALIDPARAM, "unsupported runtime parameter type");
		}
	}

	if (m_pStateMachineData.get() != nullptr)
		m_pStateMachineData->setSynchronizedConfigurationVersion(GetSchemaType(), pActiveVersion->GetVersionUUID());

	return (LibMCEnv_uint32)values.size();
}

IMachineConfigurationVersion* CMachineConfigurationType::ResetToParameterDefaults(const std::string& sUserUUID, const std::string& sName)
{
	auto sCheckedName = CMachineConfigurationVersion::checkVersionName(sName);
	auto pLatestXSD = m_pMachineConfigurationType->GetLatestXSD();
	if (pLatestXSD.get() == nullptr)
		throw ELibMCEnvInterfaceException(LIBMCENV_ERROR_INVALIDPARAM, "cannot reset a configuration type without an XSD: " + GetName());

	auto defaultValues = resolveDefaultAssetValues();
	auto sFactoryXML = buildConfigurationFromParameterDefaults(m_pStateMachineData, GetSchemaType(), GetName(), pLatestXSD->GetXSDString(), pLatestXSD->GetXSDVersion(), defaultValues, m_pMachineConfigurationType);

	LibMCData::PMachineConfigurationVersion pBaseVersion;
	auto pIterator = m_pMachineConfigurationType->ListConfigurationVersionsForXSD(pLatestXSD->GetUUID());
	while (pIterator->MoveNext()) {
		auto pCandidate = pIterator->GetCurrent();
		if ((pBaseVersion.get() == nullptr) || (pCandidate->GetNumericVersion() > pBaseVersion->GetNumericVersion()))
			pBaseVersion = pCandidate;
	}
	if (pBaseVersion.get() == nullptr)
		throw ELibMCEnvInterfaceException(LIBMCENV_ERROR_NOCONFIGURATIONVERSIONFOUND, "no configuration version exists for the latest XSD of " + GetName());

	auto pNewVersion = pBaseVersion->CreateNewVersion(sFactoryXML, sUserUUID, sCheckedName);
	if (pNewVersion.get() == nullptr)
		throw ELibMCEnvInterfaceException(LIBMCENV_ERROR_INVALIDPARAM, "could not create factory-reset configuration version for " + GetName());

	recordAssetReferencesOfVersion(pNewVersion);

	m_pMachineConfigurationType->SetActiveConfigurationVersion(pNewVersion->GetVersionUUID());
	SynchronizeParameters();

	return new CMachineConfigurationVersion(pNewVersion);
}

std::string CMachineConfigurationType::GetSynchronizedVersionUUID()
{
	if (m_pStateMachineData.get() == nullptr)
		return AMCCommon::CUtils::createEmptyUUID();

	return m_pStateMachineData->getSynchronizedConfigurationVersion(GetSchemaType());
}

LibMCData::PMachineConfigurationAsset CMachineConfigurationType::importAssetFromData(const std::string& sAssetClass, const std::string& sFileName, const std::string& sMimeType, const uint8_t* pData, uint64_t nDataSize, const std::string& sUserUUID, const std::string& sOrigin)
{
	if (m_pDataModel.get() == nullptr)
		throw ELibMCEnvInterfaceException(LIBMCENV_ERROR_INVALIDPARAM, "asset import requires a data model");
	if (!AMC::CAssetDefinition::assetClassIsValid(sAssetClass))
		throw ELibMCEnvInterfaceException(LIBMCENV_ERROR_INVALIDPARAM, "invalid asset class: " + sAssetClass);
	if ((pData == nullptr) || (nDataSize == 0))
		throw ELibMCEnvInterfaceException(LIBMCENV_ERROR_INVALIDPARAM, "asset content is empty");

	std::string sSHA256 = AMCCommon::CUtils::calculateSHA256FromData(pData, nDataSize);

	// Identical content is stored only once per type.
	auto pExistingAsset = m_pMachineConfigurationType->FindAssetBySHA256(sSHA256);
	if (pExistingAsset.get() != nullptr) {
		if (pExistingAsset->GetAssetClass() != sAssetClass)
			throw ELibMCEnvInterfaceException(LIBMCENV_ERROR_MACHINECONFIGURATIONASSETMISMATCH, "identical content is already registered with asset class " + pExistingAsset->GetAssetClass());
		return pExistingAsset;
	}

	std::string sStreamUUID = AMCCommon::CUtils::createUUID();
	std::string sMimeTypeToUse = sMimeType.empty() ? "application/octet-stream" : sMimeType;

	AMCCommon::CChrono chrono;
	auto pStorage = m_pDataModel->CreateStorage();
	pStorage->StoreNewStream(sStreamUUID, sFileName, sMimeTypeToUse, LibMCData::CInputVector<uint8_t>(pData, (size_t)nDataSize), sUserUUID, chrono.getUTCTimeStampInMicrosecondsSince1970());

	return m_pMachineConfigurationType->CreateAsset(sStreamUUID, sSHA256, sAssetClass, sFileName, sMimeTypeToUse, nDataSize, "", sOrigin, sUserUUID);
}

LibMCData::PMachineConfigurationAsset CMachineConfigurationType::importAssetFromResourceInternal(const std::string& sAssetClass, const std::string& sResourceName)
{
	if (m_pResourcePackage.get() == nullptr)
		throw ELibMCEnvInterfaceException(LIBMCENV_ERROR_INVALIDPARAM, "asset import from resource requires a resource package");

	auto pEntry = m_pResourcePackage->findEntryByName(sResourceName, true);

	std::vector<uint8_t> buffer;
	m_pResourcePackage->readEntry(sResourceName, buffer);

	return importAssetFromData(sAssetClass, pEntry->getFileName(), pEntry->getContentType(), buffer.data(), buffer.size(), MACHINECONFIGURATIONTYPE_SYSTEMUSERUUID, "resource:" + sResourceName);
}

LibMCData::PMachineConfigurationAsset CMachineConfigurationType::importAssetFromStreamInternal(const std::string& sAssetClass, const std::string& sStreamUUID, const std::string& sUserUUID, const std::string& sOrigin)
{
	if (m_pDataModel.get() == nullptr)
		throw ELibMCEnvInterfaceException(LIBMCENV_ERROR_INVALIDPARAM, "asset import requires a data model");

	auto pStorage = m_pDataModel->CreateStorage();
	std::string sNormalizedStreamUUID = AMCCommon::CUtils::normalizeUUIDString(sStreamUUID);
	if (!pStorage->StreamIsReady(sNormalizedStreamUUID))
		throw ELibMCEnvInterfaceException(LIBMCENV_ERROR_INVALIDPARAM, "storage stream is not ready: " + sNormalizedStreamUUID);

	auto pStream = pStorage->RetrieveStream(sNormalizedStreamUUID);
	std::vector<uint8_t> buffer;
	pStream->GetContent(buffer);

	return importAssetFromData(sAssetClass, pStream->GetName(), pStream->GetMIMEType(), buffer.data(), buffer.size(), sUserUUID, sOrigin);
}

IMachineConfigurationAsset* CMachineConfigurationType::ImportAssetFromBuffer(const std::string& sAssetClass, const std::string& sFileName, const std::string& sMimeType, const LibMCEnv_uint64 nBufferBufferSize, const LibMCEnv_uint8* pBufferBuffer, const std::string& sUserUUID)
{
	auto pAsset = importAssetFromData(sAssetClass, sFileName, sMimeType, pBufferBuffer, nBufferBufferSize, sUserUUID, "import");
	return new CMachineConfigurationAsset(pAsset, m_pDataModel);
}

IMachineConfigurationAsset* CMachineConfigurationType::ImportAssetFromStream(const std::string& sAssetClass, const std::string& sStreamUUID, const std::string& sUserUUID)
{
	auto pAsset = importAssetFromStreamInternal(sAssetClass, sStreamUUID, sUserUUID, "stream");
	return new CMachineConfigurationAsset(pAsset, m_pDataModel);
}

IMachineConfigurationAsset* CMachineConfigurationType::ImportAssetFromResource(const std::string& sAssetClass, const std::string& sResourceName)
{
	auto pAsset = importAssetFromResourceInternal(sAssetClass, sResourceName);
	return new CMachineConfigurationAsset(pAsset, m_pDataModel);
}

IMachineConfigurationAsset* CMachineConfigurationType::FindAssetByUUID(const std::string& sAssetUUID)
{
	auto pAsset = m_pMachineConfigurationType->FindAssetByUUID(AMCCommon::CUtils::normalizeUUIDString(sAssetUUID));
	if (pAsset.get() == nullptr)
		return nullptr;

	return new CMachineConfigurationAsset(pAsset, m_pDataModel);
}

IMachineConfigurationAssetIterator* CMachineConfigurationType::ListAssets(const std::string& sAssetClass)
{
	return new CMachineConfigurationAssetIterator(m_pMachineConfigurationType->ListAssets(sAssetClass), m_pDataModel);
}

IMachineConfigurationVersionIterator* CMachineConfigurationType::ListVersionsReferencingAsset(const std::string& sAssetUUID)
{
	return new CMachineConfigurationVersionIterator(m_pMachineConfigurationType->ListVersionsReferencingAsset(AMCCommon::CUtils::normalizeUUIDString(sAssetUUID)));
}

