#include "navigation.hpp"

#include "logging.hpp"
#include "mono_api.hpp"

namespace pfe::navigation {
namespace {

constexpr const char* kLegacyNamespace = "Sce.Vsh.ShellUI.Settings.CoreUI3";

} // namespace

bool push_resource(const char* resource) {
  if (!resource || !*resource)
    return false;
  MonoImage* legacy = mono::legacy_image();
  if (!legacy || !mono::mono_class_from_name ||
      !mono::mono_class_get_method_from_name || !mono::mono_runtime_invoke) {
    PFE_LOGE("navigation: Mono API unavailable");
    return false;
  }

  MonoClass* manager_class = mono::mono_class_from_name(
      legacy, kLegacyNamespace, "UIManager");
  if (!manager_class) {
    PFE_LOGE("navigation: UIManager class not found");
    return false;
  }
  MonoMethod* get_instance = mono::mono_class_get_method_from_name(
      manager_class, "get_Instance", 0);
  MonoMethod* push =
      mono::mono_class_get_method_from_name(manager_class, "Push", 3);
  if (!get_instance || !push) {
    PFE_LOGE("navigation: UIManager.Instance/Push not found");
    return false;
  }

  MonoObject* exception = nullptr;
  MonoObject* manager =
      mono::mono_runtime_invoke(get_instance, nullptr, nullptr, &exception);
  if (exception || !manager) {
    PFE_LOGE("navigation: UIManager.Instance unavailable (exc=%p)",
             static_cast<void*>(exception));
    return false;
  }

  MonoString* xml = mono::new_string(resource);
  if (!xml) {
    PFE_LOGE("navigation: mono_string_new failed");
    return false;
  }
  int animation = 0;
  void* args[] = {xml, nullptr, &animation};
  exception = nullptr;
  mono::mono_runtime_invoke(push, manager, args, &exception);
  if (exception) {
    PFE_LOGE("navigation: UIManager.Push(%s) threw (exc=%p)", resource,
             static_cast<void*>(exception));
    return false;
  }
  PFE_LOGI("navigation: pushed %s", resource);
  return true;
}

} // namespace pfe::navigation
