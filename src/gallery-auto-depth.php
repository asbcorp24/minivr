<?php
declare(strict_types=1);

function galleryAutoDepthExists(array $effects,string $publicRoot):bool {
    $url=$effects['parallaxDepth']??null;
    if(!is_string($url)||!preg_match('~^/uploads/depth/[a-zA-Z0-9_.-]+\\.png$~D',$url))return false;
    $path=$publicRoot.$url;
    if(!is_file($path)||is_link($path))return false;
    $info=@getimagesize($path);
    return $info&&$info[2]===IMAGETYPE_PNG&&$info[0]===$info[1]*2;
}
function galleryAutoEnableEffects(array $effects):array {
    $effects['parallaxEnabled']=true;
    $effects['rotation']=true;
    if(!is_numeric($effects['parallaxStrength']??null)||(float)$effects['parallaxStrength']<=0)$effects['parallaxStrength']=75;
    if(!is_numeric($effects['rotationSpeed']??null)||(float)$effects['rotationSpeed']<=0)$effects['rotationSpeed']=1;
    return $effects;
}
function galleryAutoDepthStep(PDO $db,int $id,string $expectedImage,string $publicRoot):array {
    $q=$db->prepare('SELECT id,image,projection,stereo,effects FROM panoramas WHERE id=?');
    $q->execute([$id]);$p=$q->fetch(PDO::FETCH_ASSOC);
    if(!$p||$p['projection']!=='360'||$p['stereo']!=='mono'||$p['image']!==$expectedImage)throw new RuntimeException('Панорама изменилась или не поддерживается.');
    $effects=json_decode((string)$p['effects'],true,512,JSON_THROW_ON_ERROR);
    if(!is_array($effects))throw new RuntimeException('Некорректные настройки панорамы.');
    if(!galleryAutoDepthExists($effects,$publicRoot))return ['needsDepth'=>true,'effects'=>$effects];
    $next=galleryAutoEnableEffects($effects);
    if($next!==$effects){
        $u=$db->prepare('UPDATE panoramas SET effects=? WHERE id=? AND image=? AND effects=?');
        $u->execute([json_encode($next,JSON_UNESCAPED_UNICODE|JSON_THROW_ON_ERROR),$id,$expectedImage,$p['effects']]);
        if($u->rowCount()!==1)throw new RuntimeException('Настройки изменены другим запросом. Повторите обработку.');
    }
    return ['needsDepth'=>false,'effects'=>$next];
}
