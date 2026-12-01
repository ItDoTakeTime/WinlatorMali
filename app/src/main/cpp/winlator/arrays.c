#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <malloc.h>
#include <stdlib.h>
#include <stdarg.h>

#include "arrays.h"
#include "string_utils.h"
#include "winlator.h"

bool ArrayBuffer_ensureCapacity(ArrayBuffer* arrayBuffer, int targetSize) {
    if (!arrayBuffer || targetSize < 0 || arrayBuffer->size < 0 || arrayBuffer->capacity < 0 || arrayBuffer->size > arrayBuffer->capacity || (!arrayBuffer->buffer && arrayBuffer->capacity != 0)) return false;
    if (targetSize <= arrayBuffer->capacity) return true;
    int newCapacity=arrayBuffer->capacity<DEFAULT_ARRAY_CAPACITY?DEFAULT_ARRAY_CAPACITY:arrayBuffer->capacity;
    while(newCapacity<targetSize){int growth=newCapacity>>1;if(growth<1)growth=1;if(newCapacity>INT_MAX-growth){newCapacity=targetSize;break;}newCapacity+=growth;}
    char* newBuffer=realloc(arrayBuffer->buffer,(size_t)newCapacity);if(!newBuffer)return false;
    memset(newBuffer+arrayBuffer->capacity,0,(size_t)(newCapacity-arrayBuffer->capacity));arrayBuffer->buffer=newBuffer;arrayBuffer->capacity=newCapacity;return true;
}

#define ARRAY_BUFFER_PUT_TYPE(arrayBuffer, type, value) \
    do { \
        if (!arrayBuffer || arrayBuffer->size > INT_MAX - (int)sizeof(type) || !ArrayBuffer_ensureCapacity(arrayBuffer, arrayBuffer->size + (int)sizeof(type))) return; \
        memcpy(arrayBuffer->buffer + arrayBuffer->size, &(value), sizeof(type)); \
        arrayBuffer->size += (int)sizeof(type); \
    } while (0)

#define ARRAY_BUFFER_GET_TYPE(arrayBuffer, type) \
    do { \
        type value = 0; \
        if (arrayBuffer && arrayBuffer->buffer && arrayBuffer->position >= 0 && arrayBuffer->position <= arrayBuffer->size && arrayBuffer->size - arrayBuffer->position >= (int)sizeof(type)) { \
            memcpy(&value, arrayBuffer->buffer + arrayBuffer->position, sizeof(type)); \
            arrayBuffer->position += (int)sizeof(type); \
        } \
        return value; \
    } while (0)

void ArrayBuffer_put(ArrayBuffer* arrayBuffer, char value) {
    if (!arrayBuffer || arrayBuffer->size == INT_MAX || !ArrayBuffer_ensureCapacity(arrayBuffer, arrayBuffer->size + 1)) return;
    arrayBuffer->buffer[arrayBuffer->size++] = value;
}

void ArrayBuffer_putShort(ArrayBuffer* arrayBuffer, short value) {
    ARRAY_BUFFER_PUT_TYPE(arrayBuffer, short, value);
}

void ArrayBuffer_putInt(ArrayBuffer* arrayBuffer, int value) {
    ARRAY_BUFFER_PUT_TYPE(arrayBuffer, int, value);
}

void ArrayBuffer_putLong(ArrayBuffer* arrayBuffer, long value) {
    ARRAY_BUFFER_PUT_TYPE(arrayBuffer, long, value);
}

void ArrayBuffer_putFloat(ArrayBuffer* arrayBuffer, float value) {
    ARRAY_BUFFER_PUT_TYPE(arrayBuffer, float, value);
}

float* ArrayBuffer_putFloat2(ArrayBuffer* arrayBuffer, float x, float y) {
    if (!arrayBuffer || arrayBuffer->size > INT_MAX - 2 * (int)sizeof(float) || !ArrayBuffer_ensureCapacity(arrayBuffer, arrayBuffer->size + 2 * (int)sizeof(float))) return NULL;
    int targetSize = arrayBuffer->size + 2 * (int)sizeof(float);
    float* vec2 = (float*)(arrayBuffer->buffer + arrayBuffer->size);
    vec2[0] = x;
    vec2[1] = y;
    arrayBuffer->size = targetSize;
    return vec2;
}

float* ArrayBuffer_putFloat3(ArrayBuffer* arrayBuffer, float x, float y, float z) {
    if (!arrayBuffer || arrayBuffer->size > INT_MAX - 3 * (int)sizeof(float) || !ArrayBuffer_ensureCapacity(arrayBuffer, arrayBuffer->size + 3 * (int)sizeof(float))) return NULL;
    int targetSize = arrayBuffer->size + 3 * (int)sizeof(float);
    float* vec3 = (float*)(arrayBuffer->buffer + arrayBuffer->size);
    vec3[0] = x;
    vec3[1] = y;
    vec3[2] = z;
    arrayBuffer->size = targetSize;
    return vec3;
}

float* ArrayBuffer_putFloat4(ArrayBuffer* arrayBuffer, float x, float y, float z, float w) {
    if (!arrayBuffer || arrayBuffer->size > INT_MAX - 4 * (int)sizeof(float) || !ArrayBuffer_ensureCapacity(arrayBuffer, arrayBuffer->size + 4 * (int)sizeof(float))) return NULL;
    int targetSize = arrayBuffer->size + 4 * (int)sizeof(float);
    float* vec4 = (float*)(arrayBuffer->buffer + arrayBuffer->size);
    vec4[0] = x;
    vec4[1] = y;
    vec4[2] = z;
    vec4[3] = w;
    arrayBuffer->size = targetSize;
    return vec4;
}

void ArrayBuffer_putDouble(ArrayBuffer* arrayBuffer, double value) {
    ARRAY_BUFFER_PUT_TYPE(arrayBuffer, double, value);
}

void ArrayBuffer_putBytes(ArrayBuffer* arrayBuffer, const void* bytes, int size) {
    if (!arrayBuffer || size < 0 || arrayBuffer->size > INT_MAX - size || !ArrayBuffer_ensureCapacity(arrayBuffer, arrayBuffer->size + size)) return;
    if (size == 0) return;
    if (!bytes) memset(arrayBuffer->buffer + arrayBuffer->size, 0, (size_t)size);
    else memcpy(arrayBuffer->buffer + arrayBuffer->size, bytes, (size_t)size);
    arrayBuffer->size += size;
}

void ArrayBuffer_putString(ArrayBuffer* arrayBuffer, const char* string, ...) {
    if (!arrayBuffer || !string) return;
    va_list args;
    va_start(args, string);
    va_list measure;
    va_copy(measure, args);
    int length = vsnprintf(NULL, 0, string, measure);
    va_end(measure);
    if (length < 0 || length == INT_MAX) { va_end(args); return; }
    size_t bufferSize = (size_t)length + 1;
    char* buffer = malloc(bufferSize);
    if (!buffer) { va_end(args); return; }
    int written = vsnprintf(buffer, bufferSize, string, args);
    va_end(args);
    if (written == length) ArrayBuffer_putBytes(arrayBuffer, buffer, length);
    free(buffer);
}

char ArrayBuffer_get(ArrayBuffer* arrayBuffer) {
    if (!arrayBuffer || !arrayBuffer->buffer || arrayBuffer->position < 0 || arrayBuffer->position >= arrayBuffer->size) return 0;
    return arrayBuffer->buffer[arrayBuffer->position++];
}

short ArrayBuffer_getShort(ArrayBuffer* arrayBuffer) {
    ARRAY_BUFFER_GET_TYPE(arrayBuffer, short);
}

int ArrayBuffer_getInt(ArrayBuffer* arrayBuffer) {
    ARRAY_BUFFER_GET_TYPE(arrayBuffer, int);
}

bool ArrayBuffer_tryGetInt(ArrayBuffer* arrayBuffer, int* value) {
    if (!arrayBuffer || !value || !arrayBuffer->buffer ||
        arrayBuffer->position < 0 || arrayBuffer->position > arrayBuffer->size ||
        arrayBuffer->size - arrayBuffer->position < (int)sizeof(*value)) return false;
    memcpy(value, arrayBuffer->buffer + arrayBuffer->position, sizeof(*value));
    arrayBuffer->position += (int)sizeof(*value);
    return true;
}

bool ArrayBuffer_tryGetShort(ArrayBuffer* arrayBuffer, short* value) {
    if (!arrayBuffer || !value || !arrayBuffer->buffer ||
        arrayBuffer->position < 0 || arrayBuffer->position > arrayBuffer->size ||
        arrayBuffer->size - arrayBuffer->position < (int)sizeof(*value)) return false;
    memcpy(value, arrayBuffer->buffer + arrayBuffer->position, sizeof(*value));
    arrayBuffer->position += (int)sizeof(*value);
    return true;
}

long ArrayBuffer_getLong(ArrayBuffer* arrayBuffer) {
    ARRAY_BUFFER_GET_TYPE(arrayBuffer, long);
}

float ArrayBuffer_getFloat(ArrayBuffer* arrayBuffer) {
    ARRAY_BUFFER_GET_TYPE(arrayBuffer, float);
}

double ArrayBuffer_getDouble(ArrayBuffer* arrayBuffer) {
    ARRAY_BUFFER_GET_TYPE(arrayBuffer, double);
}

void* ArrayBuffer_getBytes(ArrayBuffer* arrayBuffer, int size) {
    if (!arrayBuffer || !arrayBuffer->buffer || size < 0 || arrayBuffer->position < 0 ||
        arrayBuffer->position > arrayBuffer->size || size > arrayBuffer->size - arrayBuffer->position) return NULL;
    void* bytes=arrayBuffer->buffer+arrayBuffer->position;
    arrayBuffer->position+=size;
    return bytes;
}

void ArrayBuffer_skip(ArrayBuffer* arrayBuffer, int length) {
    if (!arrayBuffer || length < 0 || arrayBuffer->position < 0 || arrayBuffer->position > arrayBuffer->size ||
        length > arrayBuffer->size-arrayBuffer->position) return;
    arrayBuffer->position+=length;
}

int ArrayBuffer_available(ArrayBuffer* arrayBuffer) {
    if (!arrayBuffer || arrayBuffer->position < 0 || arrayBuffer->position > arrayBuffer->size) return 0;
    return arrayBuffer->size-arrayBuffer->position;
}

void ArrayBuffer_rewind(ArrayBuffer* arrayBuffer) {
    if (!arrayBuffer) return;
    arrayBuffer->position = 0;
    arrayBuffer->size = 0;
}

void ArrayBuffer_free(ArrayBuffer* arrayBuffer) {
    if (!arrayBuffer) return;
    if (arrayBuffer->buffer) {
        free(arrayBuffer->buffer);
        arrayBuffer->buffer = NULL;
    }

    arrayBuffer->capacity = 0;
    arrayBuffer->position = 0;
    arrayBuffer->size = 0;
}

void ArrayBuffer_copy(ArrayBuffer* src, ArrayBuffer* dst) {
    if (!src || !dst || src == dst || src->size < 0 || (src->size > 0 && !src->buffer)) return;
    char* copy = NULL;
    if (src->size > 0) {
        copy = malloc((size_t)src->size);
        if (!copy) return;
        memcpy(copy, src->buffer, (size_t)src->size);
    }
    ArrayBuffer_free(dst);
    dst->buffer=copy;
    dst->capacity=dst->size=src->size;
    dst->position=src->position <= src->size && src->position >= 0 ? src->position : 0;
}

static int intCompare(const void * a, const void * b) {
    int left = *(const int*)a;
    int right = *(const int*)b;
    return (left > right) - (left < right);
}

static int hashCode(const char* key) {
    uint32_t hash = 0;
    for (const unsigned char* p = (const unsigned char*)key; *p; p++)
        hash = hash * UINT32_C(31) + (uint32_t)*p;
    int result;
    memcpy(&result, &hash, sizeof(result));
    return result;
}

bool IntArray_tryAdd(IntArray* intArray, int value) {
    if (!intArray || intArray->size < 0 || intArray->capacity < 0 ||
        intArray->size > intArray->capacity || intArray->size == INT_MAX) return false;
    if (intArray->size + 1 > intArray->capacity) {
        int required = intArray->size + 1;
        int newCapacity = DEFAULT_ARRAY_CAPACITY;
        if (intArray->capacity >= DEFAULT_ARRAY_CAPACITY) {
            int growth = intArray->capacity >> 1;
            newCapacity = intArray->capacity > INT_MAX - growth ? INT_MAX : intArray->capacity + growth;
        }
        if (newCapacity < required) newCapacity = required;
        if ((size_t)newCapacity > SIZE_MAX / sizeof(int)) return false;
        int* newValues = realloc(intArray->values, (size_t)newCapacity * sizeof(int));
        if (!newValues) return false;
        memset(newValues + intArray->capacity, 0, (size_t)(newCapacity - intArray->capacity) * sizeof(int));
        intArray->values = newValues;
        intArray->capacity = newCapacity;
    }
    intArray->values[intArray->size++] = value;
    return true;
}

void IntArray_add(IntArray* intArray, int value) {
    (void)IntArray_tryAdd(intArray, value);
}

void IntArray_addAt(IntArray* intArray, int index, int value) {
    if (!intArray) return;
    if (index < 0 || index >= intArray->size) {
        IntArray_add(intArray, value);
        return;
    }
    int oldSize = intArray->size;
    if (!IntArray_tryAdd(intArray, value)) return;
    memmove(intArray->values + index + 1, intArray->values + index,
            (size_t)(oldSize - index) * sizeof(int));
    intArray->values[index] = value;
}

void IntArray_addAll(IntArray* intArray, int valueCount, ...) {
    if (!intArray || valueCount <= 0) return;
    va_list valist;
    va_start(valist, valueCount);
    for (int i = 0; i < valueCount; i++) {
        int value = va_arg(valist, int);
        if (!IntArray_tryAdd(intArray, value)) break;
    }
    va_end(valist);
}

void IntArray_remove(IntArray* intArray, int offset, int count) {
    if (!intArray || !intArray->values || intArray->size < 0 || offset < 0 || count <= 0 || offset >= intArray->size) return;
    if (count > intArray->size - offset) count = intArray->size - offset;
    int remaining = intArray->size - offset - count;
    if (remaining > 0) memmove(intArray->values + offset, intArray->values + offset + count, (size_t)remaining * sizeof(int));
    int newSize = intArray->size - count;
    memset(intArray->values + newSize, 0, (size_t)count * sizeof(int));
    intArray->size = newSize;
    if (newSize == 0) IntArray_clear(intArray);
}

int IntArray_removeAt(IntArray* intArray, int index) {
    if (!intArray || index < 0 || index >= intArray->size || !intArray->values) return -1;
    int oldValue = intArray->values[index];
    IntArray_remove(intArray, index, 1);
    return oldValue;
}

void IntArray_clear(IntArray* intArray) {
    if (intArray && intArray->values) {
        free(intArray->values);
        intArray->values = NULL;
        intArray->size = 0;
        intArray->capacity = 0;
    }
}

void IntArray_sort(IntArray* intArray) {
    if (intArray && intArray->values && intArray->size > 1 && intArray->size <= intArray->capacity) qsort(intArray->values, (size_t)intArray->size, sizeof(int), intCompare);
}

int IntArray_indexOf(IntArray* intArray, int value) {
    if (!intArray || !intArray->values || intArray->size <= 0 || intArray->size > intArray->capacity) return -1;
    for (int i = 0; i < intArray->size; i++) if (intArray->values[i] == value) return i;
    return -1;
}

int ArrayList_indexOf(ArrayList* arrayList, void* element) {
    if (!arrayList || !arrayList->elements || arrayList->size <= 0 || arrayList->size > arrayList->capacity) return -1;
    for (int i = 0; i < arrayList->size; i++) if (arrayList->elements[i] == element) return i;
    return -1;
}

bool ArrayList_tryAdd(ArrayList* arrayList, void* element) {
    if (!arrayList || !element || arrayList->size < 0 || arrayList->capacity < 0 ||
        arrayList->size > arrayList->capacity || arrayList->size == INT_MAX) return false;
    if (arrayList->size + 1 > arrayList->capacity) {
        int required = arrayList->size + 1;
        int newCapacity = DEFAULT_ARRAY_CAPACITY;
        if (arrayList->capacity >= DEFAULT_ARRAY_CAPACITY) {
            if (arrayList->capacity > INT_MAX - (arrayList->capacity >> 1)) {
                newCapacity = INT_MAX;
            }
            else newCapacity = arrayList->capacity + (arrayList->capacity >> 1);
        }
        if (newCapacity < required) newCapacity = required;
        if ((size_t)newCapacity > SIZE_MAX / sizeof(void*)) return false;
        void** newElements = realloc(arrayList->elements, (size_t)newCapacity * sizeof(void*));
        if (!newElements) return false;
        memset(newElements + arrayList->capacity, 0, (size_t)(newCapacity - arrayList->capacity) * sizeof(void*));
        arrayList->elements = newElements;
        arrayList->capacity = newCapacity;
    }
    arrayList->elements[arrayList->size++] = element;
    return true;
}

void ArrayList_add(ArrayList* arrayList, void* element) {
    (void)ArrayList_tryAdd(arrayList, element);
}

void ArrayList_addAt(ArrayList* arrayList, int index, void* element) {
    if (!arrayList || !element) return;
    if (index < 0 || index >= arrayList->size) {
        ArrayList_add(arrayList, element);
        return;
    }

    int oldSize = arrayList->size;
    if (!ArrayList_tryAdd(arrayList, element)) return;
    memmove(arrayList->elements + index + 1, arrayList->elements + index,
            (size_t)(oldSize - index) * sizeof(void*));
    arrayList->elements[index] = element;
}

void ArrayList_fill(ArrayList* arrayList, int size, void* element) {
    if (!arrayList || !element || size <= 0) return;
    for (int i = 0; i < size; i++) {
        if (!ArrayList_tryAdd(arrayList, element)) break;
    }
}

void* ArrayList_removeAt(ArrayList* arrayList, int index) {
    if (!arrayList || !arrayList->elements || index < 0 || index >= arrayList->size || arrayList->size > arrayList->capacity) return NULL;

    void* element = arrayList->elements[index];
    int movedCount = arrayList->size - index - 1;
    if (movedCount > 0) memmove(arrayList->elements + index, arrayList->elements + index + 1, movedCount * sizeof(void*));
    arrayList->elements[--arrayList->size] = NULL;
    return element;
}

void ArrayList_remove(ArrayList* arrayList, void* element) {
    int index = ArrayList_indexOf(arrayList, element);
    if (index != -1) ArrayList_removeAt(arrayList, index);
}

void ArrayList_free(ArrayList* arrayList, bool freeValues) {
    if (!arrayList) return;

    if (arrayList->elements) {
        if (freeValues) {
            for (int i = 0; i < arrayList->size; i++) {
                if (arrayList->elements[i]) {
                    free(arrayList->elements[i]);
                    arrayList->elements[i] = NULL;
                }
            }
        }

        free(arrayList->elements);
        arrayList->elements = NULL;
    }

    arrayList->size = 0;
    arrayList->capacity = 0;
}

ArrayList* ArrayList_fromStrings(const char** strings, int size) {
    if (!strings || size < 0) return NULL;
    ArrayList* arrayList = calloc(1, sizeof(ArrayList));
    if (!arrayList) return NULL;
    for (int i = 0; i < size; i++) {
        if (!strings[i]) continue;
        char* copy = strdup(strings[i]);
        if (!copy || !ArrayList_tryAdd(arrayList, copy)) {
            free(copy);
            ArrayList_free(arrayList, true);
            free(arrayList);
            return NULL;
        }
    }
    return arrayList;
}

static int ArrayMap_binarySearch(ArrayMap* arrayMap, const char* key) {
    int lo = 0;
    int hi = arrayMap->size - 1;
    int hash = hashCode(key);

    while (lo <= hi) {
        int mid = (lo + hi) >> 1;
        int midHash = arrayMap->entries[mid].key ? hashCode(arrayMap->entries[mid].key) : 0;

        if (midHash < hash) {
            lo = mid + 1;
        }
        else if (midHash > hash) {
            hi = mid - 1;
        }
        else return mid;
    }
    return ~lo;
}

int ArrayMap_indexOfKey(ArrayMap* arrayMap, const char* key) {
    if (!arrayMap || !key || arrayMap->size <= 0 || !arrayMap->entries || arrayMap->size > arrayMap->capacity) return -1;
    int index = ArrayMap_binarySearch(arrayMap, key);
    if (index < 0) return index;
    if (strcmp(key, arrayMap->entries[index].key) == 0) return index;

    int end;
    int hash = hashCode(key);
    for (end = index + 1; end < arrayMap->size && hashCode(arrayMap->entries[end].key) == hash; end++) {
        if (strcmp(key, arrayMap->entries[end].key) == 0) return end;
    }

    for (int i = index - 1; i >= 0 && hashCode(arrayMap->entries[i].key) == hash; i--) {
        if (strcmp(key, arrayMap->entries[i].key) == 0) return i;
    }
    return ~end;
}

bool ArrayMap_tryPut(ArrayMap* arrayMap, const char* key, void* value) {
    if (!arrayMap || !key || arrayMap->size < 0 || arrayMap->capacity < 0 ||
        arrayMap->size > arrayMap->capacity) return false;
    int index = ArrayMap_indexOfKey(arrayMap, key);
    if (index >= 0) {
        arrayMap->entries[index].value = value;
        return true;
    }
    index = ~index;
    if (arrayMap->size == INT_MAX) return false;
    int required = arrayMap->size + 1;
    if (required > arrayMap->capacity) {
        int newCapacity = DEFAULT_ARRAY_CAPACITY;
        if (arrayMap->capacity >= DEFAULT_ARRAY_CAPACITY) {
            int growth = arrayMap->capacity >> 1;
            newCapacity = arrayMap->capacity > INT_MAX - growth ? INT_MAX : arrayMap->capacity + growth;
        }
        if (newCapacity < required) newCapacity = required;
        if ((size_t)newCapacity > SIZE_MAX / sizeof(ArrayMap_Entry)) return false;
        ArrayMap_Entry* newEntries = realloc(arrayMap->entries, (size_t)newCapacity * sizeof(ArrayMap_Entry));
        if (!newEntries) return false;
        memset(newEntries + arrayMap->capacity, 0, (size_t)(newCapacity - arrayMap->capacity) * sizeof(ArrayMap_Entry));
        arrayMap->entries = newEntries;
        arrayMap->capacity = newCapacity;
    }
    if (index < arrayMap->size)
        memmove(arrayMap->entries + index + 1, arrayMap->entries + index,
                (size_t)(arrayMap->size - index) * sizeof(ArrayMap_Entry));
    arrayMap->entries[index].key = key;
    arrayMap->entries[index].value = value;
    arrayMap->size++;
    return true;
}

void ArrayMap_put(ArrayMap* arrayMap, const char* key, void* value) {
    (void)ArrayMap_tryPut(arrayMap, key, value);
}

void* ArrayMap_get(ArrayMap* arrayMap, const char* key) {
    if (!arrayMap || !key) return NULL;
    int index = ArrayMap_indexOfKey(arrayMap, key);
    return index >= 0 ? arrayMap->entries[index].value : NULL;
}

void* ArrayMap_removeAt(ArrayMap* arrayMap, int index) {
    if (!arrayMap || !arrayMap->entries || index < 0 || index >= arrayMap->size || arrayMap->size > arrayMap->capacity) return NULL;
    void* oldValue = arrayMap->entries[index].value;
    memmove(arrayMap->entries + index, arrayMap->entries + index + 1, (arrayMap->size - (index + 1)) * sizeof(ArrayMap_Entry));
    arrayMap->size--;
    arrayMap->entries[arrayMap->size].key = NULL;
    arrayMap->entries[arrayMap->size].value = NULL;
    return oldValue;
}

void* ArrayMap_remove(ArrayMap* arrayMap, const char* key) {
    if (!arrayMap || !key) return NULL;
    int index = ArrayMap_indexOfKey(arrayMap, key);
    return index >= 0 ? ArrayMap_removeAt(arrayMap, index) : NULL;
}

void ArrayMap_free(ArrayMap* arrayMap, bool freeKeys, bool freeValues) {
    if (!arrayMap) return;
    if (arrayMap->entries) {
        for (int i = 0; i < arrayMap->capacity; i++) {
            if (freeKeys && arrayMap->entries[i].key) free(arrayMap->entries[i].key);
            if (freeValues && arrayMap->entries[i].value) free(arrayMap->entries[i].value);
        }
        free(arrayMap->entries);
        arrayMap->entries = NULL;
    }

    arrayMap->size = 0;
    arrayMap->capacity = 0;
}

#define SPARSEARRAY_BINARY_SEARCH(sparseArray, key, type) \
    int lo = 0; \
    int hi = sparseArray->size - 1;  \
    int mid; \
    type midVal; \
\
    while (lo <= hi) { \
        mid = (lo + hi) >> 1; \
        midVal = sparseArray->entries[mid].key; \
\
        if (midVal < key) { \
            lo = mid + 1; \
        } \
        else if (midVal > key) { \
            hi = mid - 1; \
        } \
        else return mid; \
    } \
    return ~lo

#define SPARSEARRAY_PUT(className, sparseArray, key, value) \
    int index = className##_indexOfKey(sparseArray, key); \
    if (index >= 0) { \
        sparseArray->entries[index].value = value; \
        return; \
    } \
\
    index = ~index; \
    ENSURE_ARRAY_CAPACITY(sparseArray->size + 1, sparseArray->capacity, sparseArray->entries, sizeof(className##_Entry)); \
\
    if (index < sparseArray->size) { \
        memmove(sparseArray->entries + index + 1, sparseArray->entries + index, (sparseArray->size - index) * sizeof(className##_Entry)); \
    } \
\
    sparseArray->entries[index].key = key; \
    sparseArray->entries[index].value = value; \
    sparseArray->size++

#define SPARSEARRAY_REMOVE_AT(className, sparseArray, index) \
    if (index >= sparseArray->size) return NULL; \
    void* oldValue = sparseArray->entries[index].value; \
    memmove(sparseArray->entries + index, sparseArray->entries + index + 1, (sparseArray->size - (index + 1)) * sizeof(className##_Entry)); \
    sparseArray->size--; \
    sparseArray->entries[sparseArray->size].key = 0; \
    sparseArray->entries[sparseArray->size].value = NULL; \
    return oldValue

#define SPARSEARRAY_FREE(sparseArray, freeValues) \
    if (sparseArray->entries) { \
        if (freeValues) { \
            for (int i = 0; i < sparseArray->capacity; i++) { \
                if (sparseArray->entries[i].value) free(sparseArray->entries[i].value); \
            } \
        } \
        free(sparseArray->entries); \
        sparseArray->entries = NULL; \
    } \
\
    sparseArray->size = 0; \
    sparseArray->capacity = 0;

int SparseArray_indexOfKey(SparseArray* sparseArray, int key) {
    if (!sparseArray || sparseArray->size <= 0 || !sparseArray->entries || sparseArray->size > sparseArray->capacity) return -1;
    SPARSEARRAY_BINARY_SEARCH(sparseArray, key, int);
}

bool SparseArray_tryPut(SparseArray* sparseArray, int key, void* value) {
    if (!sparseArray) return false;

    int index = SparseArray_indexOfKey(sparseArray, key);
    if (index >= 0) {
        sparseArray->entries[index].value = value;
        return true;
    }

    if (sparseArray->size == INT_MAX) return false;
    int targetSize = sparseArray->size + 1;
    if (targetSize > sparseArray->capacity) {
        int newCapacity;
        if (sparseArray->capacity < DEFAULT_ARRAY_CAPACITY) {
            newCapacity = DEFAULT_ARRAY_CAPACITY;
        }
        else {
            int growth = sparseArray->capacity >> 1;
            if (sparseArray->capacity > INT_MAX - growth) return false;
            newCapacity = sparseArray->capacity + growth;
        }
        if (newCapacity < targetSize) newCapacity = targetSize;
        if (newCapacity <= sparseArray->capacity ||
            (size_t)newCapacity > SIZE_MAX / sizeof(SparseArray_Entry)) return false;

        SparseArray_Entry* entries = realloc(
            sparseArray->entries, (size_t)newCapacity * sizeof(SparseArray_Entry));
        if (!entries) return false;

        memset(entries + sparseArray->capacity, 0,
               (size_t)(newCapacity - sparseArray->capacity) * sizeof(SparseArray_Entry));
        sparseArray->entries = entries;
        sparseArray->capacity = newCapacity;
    }

    index = ~index;
    if (index < sparseArray->size) {
        memmove(sparseArray->entries + index + 1, sparseArray->entries + index,
                (size_t)(sparseArray->size - index) * sizeof(SparseArray_Entry));
    }
    sparseArray->entries[index].key = key;
    sparseArray->entries[index].value = value;
    sparseArray->size = targetSize;
    return true;
}

void SparseArray_put(SparseArray* sparseArray, int key, void* value) {
    SparseArray_tryPut(sparseArray, key, value);
}

void* SparseArray_get(SparseArray* sparseArray, int key) {
    if (!sparseArray) return NULL;
    int index = SparseArray_indexOfKey(sparseArray, key);
    return index >= 0 ? sparseArray->entries[index].value : NULL;
}

void* SparseArray_removeAt(SparseArray* sparseArray, int index) {
    if (!sparseArray || !sparseArray->entries || index < 0 || index >= sparseArray->size || sparseArray->size > sparseArray->capacity) return NULL;
    SPARSEARRAY_REMOVE_AT(SparseArray, sparseArray, index);
}

void* SparseArray_remove(SparseArray* sparseArray, int key) {
    int index = SparseArray_indexOfKey(sparseArray, key);
    return index >= 0 ? SparseArray_removeAt(sparseArray, index) : NULL;
}

void SparseArray_free(SparseArray* sparseArray, bool freeValues) {
    if (!sparseArray) return;
    SPARSEARRAY_FREE(sparseArray, freeValues);
}

int SparseIntArray_indexOfKey(SparseIntArray* sparseArray, int key) {
    if (!sparseArray || sparseArray->size <= 0 || !sparseArray->entries || sparseArray->size > sparseArray->capacity) return -1;
    SPARSEARRAY_BINARY_SEARCH(sparseArray, key, int);
}

bool SparseIntArray_tryPut(SparseIntArray* sparseArray, int key, int value) {
    if (!sparseArray || sparseArray->size < 0 || sparseArray->capacity < 0 || sparseArray->size > sparseArray->capacity) return false;
    int index = SparseIntArray_indexOfKey(sparseArray, key);
    if (index >= 0) { sparseArray->entries[index].value = value; return true; }
    index = ~index;
    if (sparseArray->size == INT_MAX) return false;
    int required = sparseArray->size + 1;
    if (required > sparseArray->capacity) {
        int newCapacity = sparseArray->capacity < DEFAULT_ARRAY_CAPACITY ? DEFAULT_ARRAY_CAPACITY : sparseArray->capacity;
        if (newCapacity >= DEFAULT_ARRAY_CAPACITY) {
            int growth = newCapacity >> 1;
            if (newCapacity > INT_MAX - growth) return false;
            newCapacity += growth;
        }
        if (newCapacity < required) newCapacity = required;
        if ((size_t)newCapacity > SIZE_MAX / sizeof(SparseIntArray_Entry)) return false;
        SparseIntArray_Entry* entries = realloc(sparseArray->entries, (size_t)newCapacity * sizeof(SparseIntArray_Entry));
        if (!entries) return false;
        memset(entries + sparseArray->capacity, 0, (size_t)(newCapacity - sparseArray->capacity) * sizeof(SparseIntArray_Entry));
        sparseArray->entries = entries; sparseArray->capacity = newCapacity;
    }
    if (index < sparseArray->size) memmove(sparseArray->entries + index + 1, sparseArray->entries + index, (size_t)(sparseArray->size - index) * sizeof(SparseIntArray_Entry));
    sparseArray->entries[index].key = key; sparseArray->entries[index].value = value; sparseArray->size = required;
    return true;
}

void SparseIntArray_put(SparseIntArray* sparseArray, int key, int value) {
    (void)SparseIntArray_tryPut(sparseArray, key, value);
}

int SparseIntArray_get(SparseIntArray* sparseArray, int key) {
    if (!sparseArray) return 0;
    int index = SparseIntArray_indexOfKey(sparseArray, key);
    return index >= 0 ? sparseArray->entries[index].value : 0;
}

void SparseIntArray_removeAt(SparseIntArray* sparseArray, int index) {
    if (!sparseArray || !sparseArray->entries || index < 0 || index >= sparseArray->size) return;
    memmove(sparseArray->entries + index, sparseArray->entries + index + 1, (sparseArray->size - (index + 1)) * sizeof(SparseIntArray_Entry));
    sparseArray->size--;
    sparseArray->entries[sparseArray->size].key = 0;
    sparseArray->entries[sparseArray->size].value = 0;
}

void SparseIntArray_remove(SparseIntArray* sparseArray, int key) {
    if (!sparseArray) return;
    int index = SparseIntArray_indexOfKey(sparseArray, key);
    if (index >= 0) SparseIntArray_removeAt(sparseArray, index);
}

void SparseIntArray_free(SparseIntArray* sparseArray) {
    if (!sparseArray) return;
    if (sparseArray->entries) {
        free(sparseArray->entries);
        sparseArray->entries = NULL;
    }

    sparseArray->size = 0;
    sparseArray->capacity = 0;
}

int SparseArray64_indexOfKey(SparseArray64* sparseArray, int64_t key) {
    if (!sparseArray || sparseArray->size <= 0 || !sparseArray->entries || sparseArray->size > sparseArray->capacity) return -1;
    SPARSEARRAY_BINARY_SEARCH(sparseArray, key, int64_t);
}

bool SparseArray64_tryPut(SparseArray64* sparseArray, int64_t key, void* value) {
    if (!sparseArray || sparseArray->size < 0 || sparseArray->capacity < 0 ||
        sparseArray->size > sparseArray->capacity ||
        (sparseArray->capacity > 0 && !sparseArray->entries)) return false;
    int index = SparseArray64_indexOfKey(sparseArray, key);
    if (index >= 0) {
        sparseArray->entries[index].value = value;
        return true;
    }
    index = ~index;
    if (sparseArray->size == INT_MAX) return false;
    int required = sparseArray->size + 1;
    if (required > sparseArray->capacity) {
        int newCapacity = sparseArray->capacity < DEFAULT_ARRAY_CAPACITY ? DEFAULT_ARRAY_CAPACITY : sparseArray->capacity;
        if (newCapacity >= DEFAULT_ARRAY_CAPACITY) {
            int growth = newCapacity >> 1;
            if (newCapacity > INT_MAX - growth) return false;
            newCapacity += growth;
        }
        if (newCapacity < required) newCapacity = required;
        if ((size_t)newCapacity > SIZE_MAX / sizeof(SparseArray64_Entry)) return false;
        SparseArray64_Entry* entries = realloc(sparseArray->entries, (size_t)newCapacity * sizeof(SparseArray64_Entry));
        if (!entries) return false;
        memset(entries + sparseArray->capacity, 0, (size_t)(newCapacity - sparseArray->capacity) * sizeof(SparseArray64_Entry));
        sparseArray->entries = entries;
        sparseArray->capacity = newCapacity;
    }
    if (index < sparseArray->size)
        memmove(sparseArray->entries + index + 1, sparseArray->entries + index,
                (size_t)(sparseArray->size - index) * sizeof(SparseArray64_Entry));
    sparseArray->entries[index].key = key;
    sparseArray->entries[index].value = value;
    sparseArray->size = required;
    return true;
}

void SparseArray64_put(SparseArray64* sparseArray, int64_t key, void* value) {
    (void)SparseArray64_tryPut(sparseArray, key, value);
}

void* SparseArray64_get(SparseArray64* sparseArray, int64_t key) {
    if (!sparseArray) return NULL;
    int index = SparseArray64_indexOfKey(sparseArray, key);
    return index >= 0 ? sparseArray->entries[index].value : NULL;
}

void* SparseArray64_removeAt(SparseArray64* sparseArray, int index) {
    if (!sparseArray || !sparseArray->entries || index < 0 || index >= sparseArray->size || sparseArray->size > sparseArray->capacity) return NULL;
    SPARSEARRAY_REMOVE_AT(SparseArray64, sparseArray, index);
}

void* SparseArray64_remove(SparseArray64* sparseArray, int64_t key) {
    if (!sparseArray) return NULL;
    int index = SparseArray64_indexOfKey(sparseArray, key);
    return index >= 0 ? SparseArray64_removeAt(sparseArray, index) : NULL;
}

void SparseArray64_free(SparseArray64* sparseArray, bool freeValues) {
    if (!sparseArray) return;
    SPARSEARRAY_FREE(sparseArray, freeValues);
}

static bool ArrayDeque_ensureCapacity(ArrayDeque* arrayDeque) {
    if (!arrayDeque) return false;
    if (arrayDeque->elements) {
        int capacity = arrayDeque->size;
        return capacity >= 8 && (capacity & (capacity - 1)) == 0 &&
               arrayDeque->head >= 0 && arrayDeque->head < capacity &&
               arrayDeque->tail >= 0 && arrayDeque->tail < capacity;
    }
    if (arrayDeque->size != 0 || arrayDeque->head != 0 || arrayDeque->tail != 0) return false;
    void** elements = calloc(8, sizeof(void*));
    if (!elements) return false;
    arrayDeque->elements = elements;
    arrayDeque->head = 0;
    arrayDeque->tail = 0;
    arrayDeque->size = 8;
    return true;
}
static bool ArrayDeque_doubleCapacity(ArrayDeque* arrayDeque) {
    int capacity=arrayDeque->size;
    if (capacity<=0 || capacity>INT_MAX/2 || (size_t)(capacity*2)>SIZE_MAX/sizeof(void*)) return false;
    int newCapacity=capacity*2, count=(arrayDeque->tail-arrayDeque->head)&(capacity-1);
    void** elements=calloc((size_t)newCapacity,sizeof(void*)); if(!elements)return false;
    for(int i=0;i<count;i++)elements[i]=arrayDeque->elements[(arrayDeque->head+i)&(capacity-1)];
    free(arrayDeque->elements); arrayDeque->elements=elements; arrayDeque->head=0; arrayDeque->tail=count; arrayDeque->size=newCapacity; return true;
}
bool ArrayDeque_isEmpty(ArrayDeque* arrayDeque) { return !arrayDeque || !arrayDeque->elements || arrayDeque->head==arrayDeque->tail; }
void ArrayDeque_addFirst(ArrayDeque* arrayDeque, void* element) {
    if(!ArrayDeque_ensureCapacity(arrayDeque))return;
    int candidate=(arrayDeque->head-1)&(arrayDeque->size-1);
    if(candidate==arrayDeque->tail&&!ArrayDeque_doubleCapacity(arrayDeque))return;
    arrayDeque->head=(arrayDeque->head-1)&(arrayDeque->size-1);arrayDeque->elements[arrayDeque->head]=element;
}
void ArrayDeque_addLast(ArrayDeque* arrayDeque, void* element) {
    if(!ArrayDeque_ensureCapacity(arrayDeque))return;
    int candidate=(arrayDeque->tail+1)&(arrayDeque->size-1);
    if(candidate==arrayDeque->head&&!ArrayDeque_doubleCapacity(arrayDeque))return;
    arrayDeque->elements[arrayDeque->tail]=element;arrayDeque->tail=(arrayDeque->tail+1)&(arrayDeque->size-1);
}
void* ArrayDeque_removeFirst(ArrayDeque* arrayDeque) {
    if(!ArrayDeque_ensureCapacity(arrayDeque)||arrayDeque->head==arrayDeque->tail)return NULL;
    int head=arrayDeque->head;void* result=arrayDeque->elements[head];arrayDeque->elements[head]=NULL;arrayDeque->head=(head+1)&(arrayDeque->size-1);return result;
}
void* ArrayDeque_removeLast(ArrayDeque* arrayDeque) {
    if(!ArrayDeque_ensureCapacity(arrayDeque)||arrayDeque->head==arrayDeque->tail)return NULL;
    int tail=(arrayDeque->tail-1)&(arrayDeque->size-1);void* result=arrayDeque->elements[tail];arrayDeque->elements[tail]=NULL;arrayDeque->tail=tail;return result;
}
void* ArrayDeque_getFirst(ArrayDeque* arrayDeque) {
    if(!ArrayDeque_ensureCapacity(arrayDeque)||arrayDeque->head==arrayDeque->tail)return NULL;return arrayDeque->elements[arrayDeque->head];
}
void* ArrayDeque_getLast(ArrayDeque* arrayDeque) {
    if(!ArrayDeque_ensureCapacity(arrayDeque)||arrayDeque->head==arrayDeque->tail)return NULL;int tail=(arrayDeque->tail-1)&(arrayDeque->size-1);return arrayDeque->elements[tail];
}

void ArrayDeque_free(ArrayDeque* arrayDeque, bool freeValues) {
    if (!arrayDeque) return;
    if (arrayDeque->elements) {
        if (freeValues) {
            for (int i = 0; i < arrayDeque->size; i++) {
                if (arrayDeque->elements[i]) {
                    free(arrayDeque->elements[i]);
                    arrayDeque->elements[i] = NULL;
                }
            }
        }
        free(arrayDeque->elements);
        arrayDeque->elements = NULL;
    }

    arrayDeque->head = 0;
    arrayDeque->tail = 0;
    arrayDeque->size = 0;
}