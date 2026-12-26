/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */


#include <algorithm>
#include <bit>
#include <cassert>
#include <cctype>

#include "CategoryHandler.h"

#include "System/creg/STL_Map.h"
#include "System/StringUtil.h"
#include "System/Log/ILog.h"

#include "System/Misc/TracyDefs.h"

CR_BIND(CCategoryHandler, )

CR_REG_METADATA(CCategoryHandler, (
	CR_MEMBER(categories),
	CR_MEMBER(firstUnused)
))


static CCategoryHandler instance;


CCategoryHandler* CCategoryHandler::Instance() { return &instance; }

void CCategoryHandler::CreateInstance() { instance.Init(); }
void CCategoryHandler::RemoveInstance() { instance.Kill(); }


unsigned int CCategoryHandler::GetCategory(std::string name)
{
	RECOIL_DETAILED_TRACY_ZONE;
	StringTrimInPlace(name);
	StringToLowerInPlace(name);

	unsigned int cat = 0;

	// the empty category
	if (name.empty())
		return cat;

	if (categories.find(name) == categories.end()) {
		// this category is yet unknown
		if (firstUnused >= CCategoryHandler::GetMaxCategories()) {
			// skip this category
			LOG_L(L_WARNING, "[%s] too many unit categories (%i), skipping %s", __func__, firstUnused, name.c_str());
			cat = 0;
		} else {
			// create the category (bit field value)
			cat = (1 << firstUnused);
		}

		// if (cat == 0), this will prevent further warnings for this category
		categories[name] = cat;
		firstUnused++;
	} else {
		// this category is already known
		cat = categories[name];
	}

	return cat;
}


unsigned int CCategoryHandler::GetCategories(std::string names)
{
	RECOIL_DETAILED_TRACY_ZONE;
	unsigned int ret = 0;

	StringToLowerInPlace(names);

	// split on ' '
	std::stringstream namesStream(names);
	std::string name;

	while (std::getline(namesStream, name, ' ')) {
		if (name.empty())
			continue;

		ret |= GetCategory(name);
	}

	return ret;
}


std::vector<std::string> CCategoryHandler::GetCategoryNames(unsigned int bits) const
{
	RECOIL_DETAILED_TRACY_ZONE;
	CategoryNamePtrs namePtrs;
	const unsigned int count = GetCategoryNames(bits, namePtrs);

	std::vector<std::string> names;
	names.reserve(count);

	for (unsigned int i = 0; i < count; i++)
		names.push_back(*namePtrs[i]);

	return names;
}


unsigned int CCategoryHandler::GetCategoryNames(unsigned int bits, CategoryNamePtrs& names) const
{
	RECOIL_DETAILED_TRACY_ZONE;
	// every category has a bit of its own (or 0 if there were too many, see
	// GetCategory), so one walk over the map finds the name of each bit
	CategoryNamePtrs byBit = {};

	for (const auto& [name, bit]: categories) {
		if ((bit & bits) != 0)
			byBit[std::countr_zero(bit)] = &name;
	}

	unsigned int count = 0;

	for (const std::string* name: byBit) {
		if (name != nullptr)
			names[count++] = name;
	}

	return count;
}

