#include "ModelLoader.h"

#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/postprocess.h>

#include <algorithm>
#include <cfloat>
#include <set>
#include <cmath>

using namespace DirectX;

// 정점 위치의 최소/최대를 구해 data.boundsMin/Max에 넣는다.
static void ComputeBounds(MeshData& data)
{
    XMFLOAT3 minP(FLT_MAX, FLT_MAX, FLT_MAX);
    XMFLOAT3 maxP(-FLT_MAX, -FLT_MAX, -FLT_MAX);
    for (const Vertex& v : data.vertices)
    {
        minP.x = (std::min)(minP.x, v.position.x);  maxP.x = (std::max)(maxP.x, v.position.x);
        minP.y = (std::min)(minP.y, v.position.y);  maxP.y = (std::max)(maxP.y, v.position.y);
        minP.z = (std::min)(minP.z, v.position.z);  maxP.z = (std::max)(maxP.z, v.position.z);
    }
    data.boundsMin = minP;
    data.boundsMax = maxP;
}

// 모델 크기가 제각각(cm/m 단위 차이 등)이라 확인용으로 원점 중심, 가장 긴 변 2로 맞춘다.
// 실제 게임에서는 모델러와 단위를 정하고 이 함수는 빼야 한다.
static void NormalizeToSize2(MeshData& data)
{
    ComputeBounds(data);
    const XMFLOAT3 minP = data.boundsMin;
    const XMFLOAT3 maxP = data.boundsMax;

    const float sizeX   = maxP.x - minP.x;
    const float sizeY   = maxP.y - minP.y;
    const float sizeZ   = maxP.z - minP.z;
    const float longest = (std::max)({ sizeX, sizeY, sizeZ });
    if (longest <= 0.0f) return;

    const float scale = 2.0f / longest;
    const XMFLOAT3 center((minP.x + maxP.x) * 0.5f, (minP.y + maxP.y) * 0.5f, (minP.z + maxP.z) * 0.5f);
    for (Vertex& v : data.vertices)
    {
        v.position.x = (v.position.x - center.x) * scale;
        v.position.y = (v.position.y - center.y) * scale;
        v.position.z = (v.position.z - center.z) * scale;
    }
}

// 재질에서 베이스 컬러 텍스처의 파일 이름을 찾는다. 없으면 빈 문자열.
std::string FindDiffuseTextureName(const aiScene* scene)
{
    for (unsigned int i = 0; i < scene->mNumMaterials; ++i)
    {
        const aiMaterial* material = scene->mMaterials[i];
        aiString texPath;
        if (material->GetTexture(aiTextureType_DIFFUSE, 0, &texPath) == AI_SUCCESS ||
            material->GetTexture(aiTextureType_BASE_COLOR, 0, &texPath) == AI_SUCCESS)
        {
            const std::string full = texPath.C_Str();
            if (!full.empty() && full[0] == '*') return {};   // FBX 안에 묻힌 텍스처는 아직 지원 안 함

            // "C:\Users\...\Color.jpg" -> "Color.jpg"
            const size_t slash = full.find_last_of("/\\");
            return (slash == std::string::npos) ? full : full.substr(slash + 1);
        }
    }
    return {};
}

//12.25
// materialIndex번 재질의 기본 색(Diffuse / Base Color). 있으면 true.
// Blender 색은 선형(linear) 값이라 그대로 쓰면 어둡게 보인다.
// 우리 렌더러는 감마 보정을 안 하므로 sRGB로 바꿔서 Blender에서 보던 밝기에 맞춘다.
static bool MaterialBaseColor(const aiScene* scene, unsigned int materialIndex, XMFLOAT4& out)
{
    if (materialIndex >= scene->mNumMaterials) return false;
    const aiMaterial* mat = scene->mMaterials[materialIndex];

    aiColor4D c;
    if (mat->Get(AI_MATKEY_COLOR_DIFFUSE, c) != AI_SUCCESS &&
        mat->Get(AI_MATKEY_BASE_COLOR, c) != AI_SUCCESS)
        return false;

    auto toSRGB = [](float v) { return std::pow((std::max)(v, 0.0f), 1.0f / 2.2f); };
    out = XMFLOAT4(toSRGB(c.r), toSRGB(c.g), toSRGB(c.b), 1.0f);
    return true;
}


//[12.25] 스켈레톤.cpp에 있던 MaterialTextureName을 옮겨옴.
std::string MaterialTextureName(const aiScene* scene, unsigned int materialIndex)
{
    if (materialIndex >= scene->mNumMaterials) return {};
    const aiMaterial* mat = scene->mMaterials[materialIndex];
    aiString tex;
    if (mat->GetTexture(aiTextureType_DIFFUSE, 0, &tex) != AI_SUCCESS &&
        mat->GetTexture(aiTextureType_BASE_COLOR, 0, &tex) != AI_SUCCESS)
        return {};

    const std::string full = tex.C_Str();
    if (full.empty() || full[0] == '*') return {};      // FBX 안에 묻힌 텍스처는 미지원
    const size_t slash = full.find_last_of("/\\");
    return (slash == std::string::npos) ? full : full.substr(slash + 1);
}


MeshData LoadModel(const std::string& path, bool normalize, const std::string& textureFolder)
{
    Assimp::Importer importer;

    const unsigned int flags =
        aiProcess_Triangulate             |   // 사각형 이상의 면을 삼각형으로 쪼갬
        aiProcess_JoinIdenticalVertices   |   // 같은 정점을 합쳐 인덱스로 재사용
        aiProcess_GenSmoothNormals        |   // 법선이 없으면 만들어 줌
        aiProcess_PreTransformVertices    |   // 노드 변환을 정점에 미리 적용 (정적 메시용)
        aiProcess_ConvertToLeftHanded;        // 오른손 좌표계(Blender, FBX) -> 왼손(D3D)
                                              // = 좌표 뒤집기 + UV 뒤집기 + 감기 순서 뒤집기

    const aiScene* scene = importer.ReadFile(path, flags);
    if (!scene || (scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE) || scene->mNumMeshes == 0)
        throw std::runtime_error(std::string("Assimp: ") + importer.GetErrorString());

    //12.25추가 
    PrintMaterials(scene, path);

    // 파일 안의 메시 여러 개를 정점 버퍼 하나로 합친다.
    MeshData data;
    data.diffuseTexture = FindDiffuseTextureName(scene);

    //12.25추가 텍스쳐 읽기
    std::set<std::string> missing;      // Assets에 없는 텍스처 이름 (한 번씩만 출력)
    size_t texturedParts = 0;
    size_t coloredParts = 0;       // [12.25 추가] 텍스처 대신 재질 색을 쓴 조각 수

    //// 텍스처 이름이 있어도 파일이 Assets에 없으면 흰 텍스처가 쓰이므로,
    //// 그때는 텍스처 모드로 읽지 않는다. (흰 정점 x 흰 텍스처 = 모양이 안 보이는 흰 덩어리)
    //const bool hasTexture = !data.diffuseTexture.empty() &&
    //                        std::filesystem::exists(textureFolder + data.diffuseTexture);

    for (unsigned int m = 0; m < scene->mNumMeshes; ++m)
    {
        const aiMesh* mesh = scene->mMeshes[m];
        const uint32_t baseVertex = static_cast<uint32_t>(data.vertices.size());

        //12.25추가
        // 이 메시(재질)의 텍스처. 파일이 없으면 법선 색으로 칠해서 빠진 곳이 보이게
        std::string texName = MaterialTextureName(scene, mesh->mMaterialIndex);
        if (!texName.empty() && !std::filesystem::exists(textureFolder + texName))
        {
            missing.insert(texName);
            texName.clear();
        }
        const bool hasTexture = !texName.empty();
        if (hasTexture) ++texturedParts;

        // [12.25 추가] 텍스처가 없으면 재질 색을 쓴다
        XMFLOAT4 matColor(1.0f, 1.0f, 1.0f, 1.0f);
        const bool hasColor = !hasTexture && MaterialBaseColor(scene, mesh->mMaterialIndex, matColor);
        if (hasColor) ++coloredParts;
        //---------


        for (unsigned int i = 0; i < mesh->mNumVertices; ++i)
        {
            const aiVector3D& p = mesh->mVertices[i];

            Vertex v;
            v.position = XMFLOAT3(p.x, p.y, p.z);

            //12.25
            v.uv = mesh->HasTextureCoords(0)
                 ? XMFLOAT2(mesh->mTextureCoords[0][i].x, mesh->mTextureCoords[0][i].y)
                 : XMFLOAT2(0.0f, 0.0f);

            //// 텍스처 좌표. ConvertToLeftHanded 안에 FlipUVs가 들어 있어서 D3D 방향(위가 v=0)으로 온다.
            //if (mesh->HasTextureCoords(0))
            //{
            //    const aiVector3D& t = mesh->mTextureCoords[0][i];
            //    v.uv = XMFLOAT2(t.x, t.y);
            //}
            //else
            //{
            //    v.uv = XMFLOAT2(0.0f, 0.0f);
            //}

            // 셰이더에서 최종 색 = 텍스처 색 x 정점 색.
            // 텍스처가 있으면 정점 색을 흰색으로 두어 텍스처 색이 그대로 나오게 한다.
            // 텍스처가 없으면 전처럼 법선 방향을 색으로 칠해 입체감을 확인한다.
            //if (hasTexture)
            //{
            //    v.color = XMFLOAT4(1.0f, 1.0f, 1.0f, 1.0f);
            //}
            //else if (mesh->HasNormals())
            //{
            //    const aiVector3D& n = mesh->mNormals[i];
            //    v.color = XMFLOAT4(n.x * 0.5f + 0.5f, n.y * 0.5f + 0.5f, n.z * 0.5f + 0.5f, 1.0f);
            //}
            //else
            //{
            //    v.color = XMFLOAT4(1.0f, 1.0f, 1.0f, 1.0f);
            //}
            //data.vertices.push_back(v);

            //12.25 위에서 아래로 수정.
            // 최종 색 = 텍스처 색 x 정점 색. 텍스처가 있으면 흰색, 없으면 법선 방향 색.
            //if (hasTexture || !mesh->HasNormals())
            //{
            //    v.color = XMFLOAT4(1.0f, 1.0f, 1.0f, 1.0f);
            //}
            //else
            //{
            //    const aiVector3D& n = mesh->mNormals[i];
            //    v.color = XMFLOAT4(n.x * 0.5f + 0.5f, n.y * 0.5f + 0.5f, n.z * 0.5f + 0.5f, 1.0f);
            //}

            //12.25 최종
            // 셰이더에서 최종 색 = 텍스처 색 x 정점 색
            //   텍스처 있음 -> 흰색 (텍스처 색 그대로)
            //   재질 색 있음 -> 재질 색 (텍스처는 0번 흰색이라 이 색이 그대로 나온다)
            //   둘 다 없음  -> 법선 방향 색 (빠진 곳 확인용)
            if (hasTexture)
            {
                v.color = XMFLOAT4(1.0f, 1.0f, 1.0f, 1.0f);
            }
            else if (hasColor)
            {
                v.color = matColor;
            }
            else if (mesh->HasNormals())
            {
                const aiVector3D& n = mesh->mNormals[i];
                v.color = XMFLOAT4(n.x * 0.5f + 0.5f, n.y * 0.5f + 0.5f, n.z * 0.5f + 0.5f, 1.0f);
            }
            else
            {
                v.color = XMFLOAT4(1.0f, 1.0f, 1.0f, 1.0f);
            }


            data.vertices.push_back(v);
        }

        //12.25
        // --- 인덱스 + 서브메시 기록 ---
        SubMesh sub;
        sub.name = mesh->mName.C_Str();
        sub.texture = texName;
        sub.indexStart = static_cast<uint32_t>(data.indices.size());

        for (unsigned int f = 0; f < mesh->mNumFaces; ++f)
        {
            const aiFace& face = mesh->mFaces[f];
            if (face.mNumIndices != 3) continue;    // 점, 선은 건너뜀
            for (unsigned int k = 0; k < 3; ++k)
                data.indices.push_back(baseVertex + face.mIndices[k]);
        }

        sub.indexCount = static_cast<uint32_t>(data.indices.size()) - sub.indexStart;
        if (sub.indexCount > 0)
            data.subMeshes.push_back(sub);
    }

    if (data.indices.empty())
        throw std::runtime_error("Assimp: no triangles in " + path);

    if (normalize) NormalizeToSize2(data);
    ComputeBounds(data);

    // 크기 확인용: 출력 창에 모델 크기와 바닥(최소 y)을 찍는다.
    //char msg[256];
    //sprintf_s(msg, "[Model] %s  size %.2f x %.2f x %.2f  minY %.2f  texture '%s'%s\n",
    //          path.c_str(),
    //          data.boundsMax.x - data.boundsMin.x, data.boundsMax.y - data.boundsMin.y,
    //          data.boundsMax.z - data.boundsMin.z, data.boundsMin.y,
    //          data.diffuseTexture.c_str(), hasTexture ? "" : " (not used)");
    //OutputDebugStringA(msg);

    //12.25수정
    char msg[256];
    sprintf_s(msg, "[Model] %s  size %.2f x %.2f x %.2f  minY %.2f  parts %zu (textured %zu, colored %zu)\n",
        path.c_str(),
        data.boundsMax.x - data.boundsMin.x, data.boundsMax.y - data.boundsMin.y,
        data.boundsMax.z - data.boundsMin.z, data.boundsMin.y,
        data.subMeshes.size(), texturedParts, coloredParts);
    OutputDebugStringA(msg);

    for (const std::string& name : missing)
        OutputDebugStringA(("[Model]   missing texture: " + name + "\n").c_str());


    return data;
}

MeshData CreateCube()
{
    MeshData data;
    data.vertices =
    {
        { XMFLOAT3(-1.0f, -1.0f, -1.0f), XMFLOAT4(1.0f, 1.0f, 1.0f, 1.0f) },  // 0 흰색
        { XMFLOAT3(-1.0f, +1.0f, -1.0f), XMFLOAT4(1.0f, 0.5f, 0.0f, 1.0f) },  // 1 주황
        { XMFLOAT3(+1.0f, +1.0f, -1.0f), XMFLOAT4(1.0f, 0.0f, 0.0f, 1.0f) },  // 2 빨강
        { XMFLOAT3(+1.0f, -1.0f, -1.0f), XMFLOAT4(0.0f, 1.0f, 0.0f, 1.0f) },  // 3 초록
        { XMFLOAT3(-1.0f, -1.0f, +1.0f), XMFLOAT4(0.0f, 0.0f, 1.0f, 1.0f) },  // 4 파랑
        { XMFLOAT3(-1.0f, +1.0f, +1.0f), XMFLOAT4(1.0f, 1.0f, 0.0f, 1.0f) },  // 5 노랑
        { XMFLOAT3(+1.0f, +1.0f, +1.0f), XMFLOAT4(0.0f, 1.0f, 1.0f, 1.0f) },  // 6 하늘
        { XMFLOAT3(+1.0f, -1.0f, +1.0f), XMFLOAT4(1.0f, 0.0f, 1.0f, 1.0f) },  // 7 자홍
    };

    // 면 6개 x 삼각형 2개 x 정점 3개 = 36. 바깥에서 볼 때 시계 방향.
    data.indices =
    {
        0, 1, 2,  0, 2, 3,      // 앞 (-z)
        4, 6, 5,  4, 7, 6,      // 뒤 (+z)
        4, 5, 1,  4, 1, 0,      // 왼쪽 (-x)
        3, 2, 6,  3, 6, 7,      // 오른쪽 (+x)
        1, 5, 6,  1, 6, 2,      // 위 (+y)
        4, 0, 3,  4, 3, 7,      // 아래 (-y)
    };
    return data;
}


//12.19 추가 재질 정보 읽기 혹시 모르니까 남겨놓기
//void PrintMaterials(const aiScene* scene, const std::string& path)
//{
//    char msg[512];
//    sprintf_s(msg, "[Material] %s : materials %u, meshes %u, embedded textures %u\n",
//        path.c_str(), scene->mNumMaterials, scene->mNumMeshes, scene->mNumTextures);
//    OutputDebugStringA(msg);
//
//    for (unsigned int i = 0; i < scene->mNumMaterials; ++i)
//    {
//        const aiMaterial* mat = scene->mMaterials[i];
//        aiString name;
//        mat->Get(AI_MATKEY_NAME, name);
//        std::string line = "  [" + std::to_string(i) + "] " + name.C_Str();
//
//        for (aiTextureType type : { aiTextureType_DIFFUSE, aiTextureType_BASE_COLOR })
//        {
//            aiString tex;
//            if (mat->GetTexture(type, 0, &tex) == AI_SUCCESS)
//                line += std::string("  tex: ") + tex.C_Str();
//        }
//        OutputDebugStringA((line + "\n").c_str());
//    }
//    for (unsigned int m = 0; m < scene->mNumMeshes; ++m)
//    {
//        sprintf_s(msg, "  mesh %u -> material %u\n", m, scene->mMeshes[m]->mMaterialIndex);
//        OutputDebugStringA(msg);
//    }
//}

//12.25수정
void PrintMaterials(const aiScene* scene, const std::string& path)
{
    char msg[512];
    sprintf_s(msg, "[Material] %s : materials %u, meshes %u, embedded textures %u\n",
        path.c_str(), scene->mNumMaterials, scene->mNumMeshes, scene->mNumTextures);
    OutputDebugStringA(msg);

    for (unsigned int i = 0; i < scene->mNumMaterials; ++i)
    {
        aiString name;
        scene->mMaterials[i]->Get(AI_MATKEY_NAME, name);
        const std::string tex = MaterialTextureName(scene, i);

        char colorText[64] = "no color";
        XMFLOAT4 col;
        if (MaterialBaseColor(scene, i, col))
            sprintf_s(colorText, "color %.2f %.2f %.2f", col.x, col.y, col.z);

        OutputDebugStringA(("  [" + std::to_string(i) + "] " + name.C_Str() + "  " + colorText +
            (tex.empty() ? "" : "  tex: " + tex) + "\n").c_str());
    }
}