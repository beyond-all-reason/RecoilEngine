/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "System/creg/creg_cond.h"
#include "System/creg/Serializer.h"
#include "System/creg/STL_Map.h"
#include <fstream>
#include <new>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>
#include <stdio.h>

#include <catch_amalgamated.hpp>


struct EmbeddedObj {
	CR_DECLARE_STRUCT(EmbeddedObj);
	int value;
};

CR_BIND(EmbeddedObj, );
CR_REG_METADATA(EmbeddedObj, CR_MEMBER(value));

enum EnumClass {
	A,
	B,
	C,
	D
};

struct TestObj {
	CR_DECLARE(TestObj);

	TestObj() {
		bvar = false;
		intvar = 0;
		fvar = 0.f;
		enumVar = A;
		for(int a=0;a<5;a++) sarray[a] = 0;
		children[0] = children[1] = 0;
		embeddedPtr = &embedded;
	}
	virtual ~TestObj() {
		if (children[0]) delete children[0];
	}

	// creg creates loaded instances with the aligned operator new; allocate
	// and free every TestObj the same way, so that delete matches both
	static void* operator new(std::size_t size) { return ::operator new(size, std::align_val_t{alignof(TestObj)}); }
	static void* operator new(std::size_t, void* place) noexcept { return place; } // creg constructs in place
	static void operator delete(void* ptr) { ::operator delete(ptr, std::align_val_t{alignof(TestObj)}); }

	bool bvar;
	int intvar;
	float fvar;
	EnumClass enumVar;
	std::string str;
	int sarray[5];
	std::vector<int> darray;
	spring::unordered_map<std::string, int> strmap;
	spring::unordered_map<int, std::string> intmap;

	EmbeddedObj* embeddedPtr;
	TestObj* children[2];
	EmbeddedObj embedded;

	//this test fails atm
	//std::vector<EmbeddedObj>  embeddeds;
	//std::vector<EmbeddedObj*> embeddedPtrs;
};

CR_BIND(TestObj, );
CR_REG_METADATA(TestObj, (
	CR_MEMBER(bvar),
	CR_MEMBER(intvar),
	CR_MEMBER(fvar),
	CR_MEMBER(enumVar),
	CR_MEMBER(str),
	CR_MEMBER(sarray),
	CR_MEMBER(darray),
	CR_MEMBER(strmap),
	CR_MEMBER(intmap),
	CR_MEMBER(children),
	CR_MEMBER(embedded),
	CR_MEMBER(embeddedPtr)//,
	//CR_MEMBER(embeddeds),
	//CR_MEMBER(embeddedPtrs)
));


static void savetest(std::ostream* os)
{
	// root obj
	TestObj* o = new TestObj;
	o->darray.push_back(3);
	for (int a = 0; a < 100; a++) {
		o->strmap["key" + std::to_string(a)] = a;
		o->intmap[a] = "value" + std::to_string(a);
	}
	o->bvar = true;
	o->intvar = 1;
	o->fvar = 666.666f;
	o->enumVar = EnumClass::C;
	o->str = "Hi!";
	for (int a=0;a<5;a++) o->sarray[a]=a+10;
	//o->embeddeds.resize(10);

	// secondary obj
	TestObj* c = new TestObj;
	c->intvar = 144;
	//c->embeddeds.resize(5);

	// link o & c
	o->children[0] = c;
	o->children[1] = c;
	//for (int a=0;a<o->embeddeds.size();a++) c->embeddedPtrs.push_back(&o->embeddeds[a]);
	//for (int a=0;a<c->embeddeds.size();a++) o->embeddedPtrs.push_back(&c->embeddeds[a]);

	// save
	creg::COutputStreamSerializer ss;
	ss.SavePackage(os, o, o->GetClass());

	delete(o);
}


static void* loadtest(std::istream* is)
{
	void* root;
	creg::Class* rootCls;

	// load
	creg::CInputStreamSerializer ss;
	ss.LoadPackage(is, root, rootCls);

	return root;
}


static bool test_creg_members(TestObj* obj)
{
	if (obj->darray.size() != 1 || obj->darray[0] != 3) return false;
	if (!obj->bvar) return false;
	if (obj->intvar != 1) return false;
	if (obj->fvar != 666.666f) return false;
	if (obj->enumVar != EnumClass::C) return false;
	if (obj->str != "Hi!") return false;

	for (int a=0; a<5; a++) if (obj->sarray[a] != a+10) return false;
	return true;
}


static bool test_creg_maps(TestObj* obj)
{
	if (obj->strmap.size() != 100 || obj->intmap.size() != 100) return false;

	for (int a = 0; a < 100; a++) {
		const std::string key = "key" + std::to_string(a);

		const auto strIt = obj->strmap.find(std::string_view(key));
		if (strIt == obj->strmap.end() || strIt->first != key || strIt->second != a) return false;

		const auto intIt = obj->intmap.find(a);
		if (intIt == obj->intmap.end() || intIt->second != "value" + std::to_string(a)) return false;
	}

	return true;
}


static bool test_creg_pointers(TestObj* obj)
{
	if (obj->children[0] != obj->children[1]) return false;
	if (obj->children[0]->intvar != 144) return false;
	if (obj->embeddedPtr != &obj->embedded) return false;

	/*TestObj* c = obj->children[0];
	if (obj->embeddeds.size() != 10) return false;
	if (  c->embeddeds.size() != 5)  return false;
	for (int a=0; a < obj->embeddeds.size(); a++) if (  c->embeddedPtrs[a] != &obj->embeddeds[a]) return false;
	for (int a=0; a <   c->embeddeds.size(); a++) if (obj->embeddedPtrs[a] !=   &c->embeddeds[a]) return false;*/

	return true;
}



TEST_CASE("CregLoadSave")
{
	// save state
	std::stringstream ss(std::ios::in | std::ios::out | std::ios::binary);
	savetest(&ss);

	// load state
	TestObj* root = (TestObj*)loadtest(&ss);

	// test it
	INFO("test root obj");
	CHECK(dynamic_cast<TestObj*>(root));
	INFO("test class members");
	CHECK(test_creg_members(root));
	INFO("test class maps");
	CHECK(test_creg_maps(root));
	INFO("test class pointers");
	CHECK(test_creg_pointers(root));

	delete root;
}
