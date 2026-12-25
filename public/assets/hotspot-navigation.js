// Resolve a scene portal against the current tour payload first. The SQL alias
// is a fallback for older or partially migrated hotspot rows.
export function resolveSceneHotspotTarget(hotspot, scenes = []) {
  if (hotspot?.type !== 'scene') return null;
  const sceneId = Number(hotspot.target_scene_id);
  if (!Number.isSafeInteger(sceneId) || sceneId <= 0) return null;
  const scene = Array.isArray(scenes)
    ? scenes.find(item => Number(item?.id) === sceneId)
    : null;
  const panoramaId = Number(scene?.panorama_id || hotspot.target_panorama_id);
  if (!Number.isSafeInteger(panoramaId) || panoramaId <= 0) return null;
  return { sceneId, panoramaId };
}
