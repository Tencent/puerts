'use strict';
const { UE, reporter, test, step, eq, assert, run } = require('./framework.js');
const state = {};

test('keep only a member of a copied struct', () => {
    const parent = new UE.PuertsTestObject().MakeStruct(8, 'outer');
    state.parent = new WeakRef(parent);
    state.arr = parent.Arr;
    assert(!Object.prototype.hasOwnProperty.call(state.arr, 0), 'outer must not be a visible index');
    state.arr[0] = 'user value';
    eq(parent.Arr[0], 'user value', 'cache hit preserves script properties');
    parent.back = state.arr; // exercise cycle collection once the last root is gone
});

test('keep only a member of a native class', () => {
    const parent = new (require('cpp').FPuertsTestCppOuter)();
    state.cppParent = new WeakRef(parent);
    state.child = parent.Child;
    state.child.X = 17;
});

test('keep a nested array through GetRef on a UObject member', () => {
    const owner = new UE.PuertsTestObject();
    state.owner = owner;
    const list = owner.StructArray;
    list.Add(owner.MakeStruct(6, 'nested'));
    const element = list.GetRef(0);
    state.memberList = new WeakRef(list);
    state.element = new WeakRef(element);
    state.values = element.Arr;
    eq(list.GetRef(0).Arr, state.values);
});

test('keep a borrowed map value', () => {
    const map = UE.NewMap(UE.BuiltinString, UE.PuertsTestStruct);
    map.Add('item', new UE.PuertsTestObject().MakeStruct(3, 'map'));
    state.map = new WeakRef(map);
    state.mapValue = map.GetRef('item');
});

test('keep a borrowed set element', () => {
    const set = UE.NewSet(UE.Vector);
    set.Add(new UE.Vector(4, 5, 6));
    state.set = new WeakRef(set);
    state.setValue = set.GetRef(0);
});

test('only object-backed FText borrows array storage', () => {
    const texts = UE.NewArray(UE.BuiltinText);
    texts.Add(new UE.PuertsTestObject().MakeText('borrowed'));
    state.texts = new WeakRef(texts);
    state.text = texts.GetRef(0);
});

test('direct UObject properties do not retain their JS owner', () => {
    const parent = new UE.PuertsTestObject();
    reporter.Holder = parent; // keep the native object alive independently
    state.object = new WeakRef(parent);
    state.direct = parent.StaticStructValue;
    assert(state.direct, 'statically bound property');
    eq(state.direct, parent.StructValue);
});

test('fixed array on a GetRef element of a returned array', () => {
    const list = UE.PuertsTestReporter.MakeOuterArray();
    const item = list.GetRef(0);
    state.list = new WeakRef(list);
    state.item = new WeakRef(item);
    state.ints = item.FixedInts;
    state.copy = list.Get(0);
    item.Objects.Set(0, reporter);
    eq(item.Objects.GetRef(0), reporter);
});

step(() => {
    test('the member keeps the struct alive', () => {
        assert(state.parent.deref(), 'struct collected while the member is live');
        eq(state.arr.Get(1), 9);
        state.arr = undefined;
    });
    test('the native member keeps its owner alive', () => {
        assert(state.cppParent.deref(), 'native owner collected while its member is live');
        eq(state.child.X, 17);
        state.child = undefined;
    });
    test('the nested array retains both wrappers', () => {
        assert(state.memberList.deref(), 'member array collected');
        assert(state.element.deref(), 'GetRef element collected');
        eq(state.values.Get(0), 6);
        state.values = undefined;
    });
    test('the map remains alive while its value is borrowed', () => {
        assert(state.map.deref(), 'map collected');
        eq(state.mapValue.X, 3);
        state.mapValue = undefined;
    });
    test('the set remains alive while its element is borrowed', () => {
        assert(state.set.deref(), 'set collected');
        eq(state.setValue.X, 4);
        state.setValue = undefined;
    });
    test('FText lifetime', () => {
        eq(!!state.texts.deref(), typeof state.text === 'object');
        eq(typeof state.text === 'string' ? state.text : state.text.ToString(), 'borrowed');
        state.text = undefined;
    });
    test('the direct UObject wrapper was released', () => {
        eq(state.object.deref(), undefined);
        state.direct = undefined;
        reporter.Holder = undefined;
    });
    test('fixed array keeps its owners alive', () => {
        assert(state.item.deref(), 'element collected while its fixed array is live');
        assert(state.list.deref(), 'returned array collected while its element is live');
        eq(state.ints.Get(1), 42);
        state.ints = undefined;
    });
});

step(() => {
    test('owners released after GC', () => {
        eq(state.parent.deref(), undefined);
        eq(state.cppParent.deref(), undefined);
        eq(state.memberList.deref(), undefined);
        eq(state.element.deref(), undefined, 'GetRef element still alive');
        eq(state.map.deref(), undefined);
        eq(state.set.deref(), undefined);
        eq(state.texts.deref(), undefined);
        eq(state.item.deref(), undefined);
        eq(state.list.deref(), undefined);
        eq(state.copy.FixedInts.Get(1), 42);
    });
});

run();
