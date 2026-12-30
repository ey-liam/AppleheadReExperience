#pragma once

#include <cstddef>
#include <windows.h>

// Minimal ATL CComPtr compatibility header when MSVC ATL (atlbase.h) is not installed.
template <typename T>
class CComPtr {
 public:
  CComPtr() noexcept = default;
  CComPtr(std::nullptr_t) noexcept {}
  CComPtr(T* ptr) noexcept : p(ptr) {
    if (p) p->AddRef();
  }
  CComPtr(const CComPtr& other) noexcept : p(other.p) {
    if (p) p->AddRef();
  }
  CComPtr(CComPtr&& other) noexcept : p(other.p) { other.p = nullptr; }
  ~CComPtr() { Release(); }

  CComPtr& operator=(T* ptr) noexcept {
    if (p != ptr) {
      if (ptr) ptr->AddRef();
      Release();
      p = ptr;
    }
    return *this;
  }
  CComPtr& operator=(const CComPtr& other) noexcept { return (*this = other.p); }
  CComPtr& operator=(CComPtr&& other) noexcept {
    if (this != &other) {
      Release();
      p = other.p;
      other.p = nullptr;
    }
    return *this;
  }

  void Release() noexcept {
    if (p) {
      p->Release();
      p = nullptr;
    }
  }

  void Attach(T* ptr) noexcept {
    Release();
    p = ptr;
  }

  T* Detach() noexcept {
    T* ret = p;
    p = nullptr;
    return ret;
  }

  HRESULT CopyTo(T** ppT) const noexcept {
    if (!ppT) return E_POINTER;
    *ppT = p;
    if (p) p->AddRef();
    return S_OK;
  }

  T* operator->() const noexcept { return p; }
  T** operator&() noexcept {
    Release();
    return &p;
  }
  operator T*() const noexcept { return p; }
  explicit operator bool() const noexcept { return p != nullptr; }
  bool operator!() const noexcept { return p == nullptr; }

  T* p = nullptr;
};
