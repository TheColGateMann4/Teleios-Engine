#pragma once

// meshes of the entity and of its descendants are view models, such as a weapon in a first person view: ViewModelPass draws
// them over the scene with the view model projection of the active camera (CameraSettings), and they cast no shadow.
// Has to be there before the meshes are initialized, and stays
struct ViewModelComponent
{

};
