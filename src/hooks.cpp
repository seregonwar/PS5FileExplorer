#include "hooks.hpp"

#include "debug_settings_xml.hpp"
#include "explorer_pages.hpp"
#include "logging.hpp"
#include "mono_api.hpp"
#include "resources.hpp"

#include <cstdint>
#include <onion/detour.h>

namespace pfe::hooks {
namespace {

using GetManifestResourceStreamFn = MonoObject* (*)(MonoObject*, MonoString*);
using OnPressedFn = int (*)(MonoObject*, MonoObject*, MonoObject*);
using GetHandlerFn = MonoObject* (*)(MonoObject*, MonoString*);
using GetStringFn = MonoString* (*)(MonoObject*, MonoString*);

GetManifestResourceStreamFn g_orig_get_manifest = nullptr;
OnPressedFn g_orig_on_pressed = nullptr;
GetHandlerFn g_orig_get_handler = nullptr;
GetStringFn g_orig_get_string = nullptr;

MonoObject* g_generic_handler = nullptr;
uint32_t g_generic_handler_handle = 0;

MonoObject* generic_settings_handler() {
  if (g_generic_handler)
    return g_generic_handler;
  MonoImage* legacy = mono::legacy_image();
  MonoDomain* domain = mono::current_domain();
  if (!legacy || !domain || !mono::mono_class_from_name ||
      !mono::mono_class_get_method_from_name || !mono::mono_object_new ||
      !mono::mono_runtime_invoke) {
    PFE_LOGE("hooks: generic SettingsHandler prerequisites unavailable");
    return nullptr;
  }
  MonoClass* klass = mono::mono_class_from_name(
      legacy, "Sce.Vsh.ShellUI.Settings.CoreUI3", "SettingsHandler");
  if (!klass) {
    PFE_LOGE("hooks: SettingsHandler class not found");
    return nullptr;
  }
  MonoMethod* ctor =
      mono::mono_class_get_method_from_name(klass, ".ctor", 0);
  if (!ctor) {
    PFE_LOGE("hooks: SettingsHandler .ctor not found");
    return nullptr;
  }
  MonoObject* object = mono::mono_object_new(domain, klass);
  if (!object) {
    PFE_LOGE("hooks: SettingsHandler allocation failed");
    return nullptr;
  }
  MonoObject* exception = nullptr;
  mono::mono_runtime_invoke(ctor, object, nullptr, &exception);
  if (exception) {
    PFE_LOGE("hooks: SettingsHandler .ctor threw (exc=%p)",
             static_cast<void*>(exception));
    return nullptr;
  }
  if (mono::mono_gchandle_new)
    g_generic_handler_handle = mono::mono_gchandle_new(object, 1);
  g_generic_handler = object;
  PFE_LOGI("hooks: created generic SettingsHandler for custom pages");
  return object;
}

bool hook_method(const char* tag, MonoImage* image, const char* name_space,
                 const char* klass_name, const char* method_name, int argc,
                 void* hook, void** original, bool required) {
  if (!image) {
    if (required)
      PFE_LOGE("hook %s: image unavailable", tag);
    return false;
  }
  MonoClass* klass = mono::mono_class_from_name(image, name_space, klass_name);
  if (!klass) {
    if (required)
      PFE_LOGE("hook %s: class %s.%s not found", tag, name_space, klass_name);
    return false;
  }
  MonoMethod* method = mono::mono_class_get_method_from_name(
      klass, method_name, argc);
  if (!method) {
    if (required)
      PFE_LOGE("hook %s: method %s(%d) not found", tag, method_name, argc);
    return false;
  }
  void* address = mono::compile_method(method);
  if (!address) {
    if (required)
      PFE_LOGE("hook %s: mono_compile_method returned null", tag);
    return false;
  }
  DetourHandle handle{};
  if (!InstallDetourWithHandle(reinterpret_cast<uint64_t>(address), hook,
                               original, &handle, required)) {
    if (required)
      PFE_LOGE("hook %s: detour failed at %p", tag, address);
    return false;
  }
  PFE_LOGI("hook %s: installed at %p -> %p (trampoline %p)", tag, address,
           hook, original ? *original : nullptr);
  return true;
}

MonoObject* GetManifestResourceStream_Hook(MonoObject* instance,
                                            MonoString* file_name) {
  if (!file_name)
    return g_orig_get_manifest ? g_orig_get_manifest(instance, file_name)
                               : nullptr;
  const std::string resource = mono::string_text(file_name);
  if (resource.empty())
    return g_orig_get_manifest ? g_orig_get_manifest(instance, file_name)
                               : nullptr;

  std::string xml;
  bool ours = false;
  if (resource == kDebugSettingsXmlResource) {
    // The top-level RN Settings "File Explorer" item targets
    // DebugSettingsScreen. Serve the explorer root as the DebugSettings plugin
    // root resource so the page opens directly into File Explorer.
    if (pages::route_resource(kExplorerRootResource, &xml)) {
      ours = true;
      PFE_LOGI("manifest: serving File Explorer root as DebugSettings root");
    }
  } else if (resource == kStockDebugSettingsResource) {
    xml = debug_settings_modified_xml();
    ours = true;
    PFE_LOGI("manifest: serving stock Debug Settings page");
  } else if (pages::route_resource(resource, &xml)) {
    ours = true;
  }

  if (!ours)
    return g_orig_get_manifest ? g_orig_get_manifest(instance, file_name)
                               : nullptr;

  MonoObject* stream = nullptr;
  if (mono::create_memory_stream(xml, mono::current_domain(), &stream))
    return stream;

  PFE_LOGE("manifest: failed to build MemoryStream for %s", resource.c_str());
  return g_orig_get_manifest ? g_orig_get_manifest(instance, file_name)
                             : nullptr;
}

bool is_ours_id(const std::string& id) {
  return id == "id_fileexplorer" || id.rfind("id_fileexplorer_", 0) == 0;
}

int OnPressed_Hook(MonoObject* instance, MonoObject* element, MonoObject* event) {
  if (element) {
    const std::string id = mono::property_string(element, "Id");
    if (!id.empty() && is_ours_id(id)) {
      if (pages::handle_press(id)) {
        PFE_LOGD("press: consumed %s", id.c_str());
        return 0;
      }
      // Links to generated pages (id_fileexplorer_node_* / _file_*) must
      // continue through the native Settings navigation handler.
    }
  }
  return g_orig_on_pressed
             ? g_orig_on_pressed(instance, element, event)
             : 0;
}

MonoObject* GetHandler_Hook(MonoObject* instance, MonoString* id) {
  if (id) {
    const std::string page_id = mono::string_text(id);
    if (is_ours_id(page_id)) {
      if (MonoObject* handler = generic_settings_handler())
        return handler;
      PFE_LOGE("hooks: no generic handler for custom page %s",
               page_id.c_str());
    }
  }
  return g_orig_get_handler ? g_orig_get_handler(instance, id) : nullptr;
}

MonoString* GetString_Hook(MonoObject* instance, MonoString* source) {
  if (!source)
    return g_orig_get_string ? g_orig_get_string(instance, source) : source;
  const std::string key = mono::string_text(source);
  if (key.rfind("msg_", 0) != 0)
    return source;
  return g_orig_get_string ? g_orig_get_string(instance, source) : source;
}

} // namespace

bool install_all() {
  mono::ensure_thread_attached();
  MonoImage* legacy = mono::legacy_image();
  MonoImage* mscorlib = mono::mscorlib_image();
  if (!legacy || !mscorlib) {
    PFE_LOGE("hooks: Mono images unavailable");
    return false;
  }

  bool ok = true;

  if (!hook_method("GetManifestResourceStream", mscorlib,
                   "System.Reflection", "RuntimeAssembly",
                   "GetManifestResourceStream", 1,
                   reinterpret_cast<void*>(&GetManifestResourceStream_Hook),
                   reinterpret_cast<void**>(&g_orig_get_manifest), false) ||
      !g_orig_get_manifest) {
    if (!hook_method("GetManifestResourceStream.Assembly", mscorlib,
                     "System.Reflection", "Assembly",
                     "GetManifestResourceStream", 1,
                     reinterpret_cast<void*>(&GetManifestResourceStream_Hook),
                     reinterpret_cast<void**>(&g_orig_get_manifest), true))
      ok = false;
  }

  if (!hook_method("SettingPage.OnPressed", legacy,
                   "Sce.Vsh.ShellUI.Settings.CoreUI3", "SettingPage",
                   "OnPressed", 2, reinterpret_cast<void*>(&OnPressed_Hook),
                   reinterpret_cast<void**>(&g_orig_on_pressed), true))
    ok = false;

  if (!hook_method("SettingsPlugin.GetString", legacy,
                   "Sce.Vsh.ShellUI.Settings.CoreUI3", "SettingsPlugin",
                   "GetString", 1, reinterpret_cast<void*>(&GetString_Hook),
                   reinterpret_cast<void**>(&g_orig_get_string), false))
    PFE_LOGW("hooks: SettingsPlugin.GetString hook unavailable");

  if (!hook_method("DebugSettings.Plugin.GetHandler", legacy,
                   "Sce.Vsh.ShellUI.Settings.DebugSettings", "Plugin",
                   "GetHandler", 1, reinterpret_cast<void*>(&GetHandler_Hook),
                   reinterpret_cast<void**>(&g_orig_get_handler), true))
    ok = false;

  return ok;
}

} // namespace pfe::hooks
