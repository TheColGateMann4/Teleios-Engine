#include "UiDocumentComponent.h"

void Describe(TypeBuilder<UiDocumentComponent>& type)
{
	type.SetName("UiDocument");
	type.Field("document", &UiDocumentComponent::document);
	type.Field("isShown", &UiDocumentComponent::isShown);
	type.Field("isModal", &UiDocumentComponent::isModal);
	type.Field("order", &UiDocumentComponent::order).SetLimits(-1000.0, 1000.0);
}
