import React, { Suspense } from 'react';
import { PortalLoadingFallback } from '../../shared-interface/PortalLoadingFallback.js';

const LazyHomePage = React.lazy(() =>
  import('./HomePage.js').then((module) => ({ default: module.HomePage }))
);
const LazyAboutAndGuidesPage = React.lazy(() =>
  import('./AboutAndGuidesPage.js').then((module) => ({ default: module.AboutAndGuidesPage }))
);
const LazyWorldAtlasPage = React.lazy(() =>
  import('./WorldAtlasPage.js').then((module) => ({ default: module.WorldAtlasPage }))
);
const LazyServerStatusPage = React.lazy(() =>
  import('./ServerStatusPage.js').then((module) => ({ default: module.ServerStatusPage }))
);
const LazyLeaderboardsPage = React.lazy(() =>
  import('./LeaderboardsPage.js').then((module) => ({ default: module.LeaderboardsPage }))
);
const LazyWebStorePage = React.lazy(() =>
  import('./WebStorePage.js').then((module) => ({ default: module.WebStorePage }))
);
const LazyDownloadPage = React.lazy(() =>
  import('./DownloadPage.js').then((module) => ({ default: module.DownloadPage }))
);
const LazyNewsPage = React.lazy(() =>
  import('./NewsPage.js').then((module) => ({ default: module.NewsPage }))
);
const LazyNewsArticlePage = React.lazy(() =>
  import('./NewsArticlePage.js').then((module) => ({ default: module.NewsArticlePage }))
);
const LazyArmoryProfilePage = React.lazy(() =>
  import('./ArmoryProfilePage.js').then((module) => ({ default: module.ArmoryProfilePage }))
);
const LazyMediaGalleryPage = React.lazy(() =>
  import('./MediaGalleryPage.js').then((module) => ({ default: module.MediaGalleryPage }))
);

function HomePage(props: React.ComponentProps<typeof LazyHomePage>): React.ReactElement {
  return (
    <Suspense fallback={null}>
      <LazyHomePage {...props} />
    </Suspense>
  );
}

function AboutAndGuidesPage(): React.ReactElement {
  return (
    <Suspense fallback={<PortalLoadingFallback />}>
      <LazyAboutAndGuidesPage />
    </Suspense>
  );
}

function WorldAtlasPage(): React.ReactElement {
  return (
    <Suspense fallback={<PortalLoadingFallback />}>
      <LazyWorldAtlasPage />
    </Suspense>
  );
}

function ServerStatusPage(): React.ReactElement {
  return (
    <Suspense fallback={<PortalLoadingFallback />}>
      <LazyServerStatusPage />
    </Suspense>
  );
}

function LeaderboardsPage(): React.ReactElement {
  return (
    <Suspense fallback={<PortalLoadingFallback />}>
      <LazyLeaderboardsPage />
    </Suspense>
  );
}

function WebStorePage(): React.ReactElement {
  return (
    <Suspense fallback={<PortalLoadingFallback />}>
      <LazyWebStorePage />
    </Suspense>
  );
}

function DownloadPage(): React.ReactElement {
  return (
    <Suspense fallback={<PortalLoadingFallback />}>
      <LazyDownloadPage />
    </Suspense>
  );
}

function NewsPage(): React.ReactElement {
  return (
    <Suspense fallback={<PortalLoadingFallback />}>
      <LazyNewsPage />
    </Suspense>
  );
}

function NewsArticlePage(props: React.ComponentProps<typeof LazyNewsArticlePage>): React.ReactElement {
  return (
    <Suspense fallback={<PortalLoadingFallback />}>
      <LazyNewsArticlePage {...props} />
    </Suspense>
  );
}

function ArmoryProfilePage(
  props: React.ComponentProps<typeof LazyArmoryProfilePage>
): React.ReactElement {
  return (
    <Suspense fallback={<PortalLoadingFallback />}>
      <LazyArmoryProfilePage {...props} />
    </Suspense>
  );
}

function MediaGalleryPage(): React.ReactElement {
  return (
    <Suspense fallback={<PortalLoadingFallback />}>
      <LazyMediaGalleryPage />
    </Suspense>
  );
}

export {
  HomePage,
  NewsPage,
  NewsArticlePage,
  AboutAndGuidesPage,
  WorldAtlasPage,
  ArmoryProfilePage,
  MediaGalleryPage,
  ServerStatusPage,
  LeaderboardsPage,
  WebStorePage,
  DownloadPage,
};

export interface PublicWebsiteRoutesProps {
  currentPath: string;
}

function safeDecodeUriSegment(segment: string): string {
  try {
    return decodeURIComponent(segment);
  } catch {
    return segment;
  }
}

export function PublicWebsiteRoutes({ currentPath }: PublicWebsiteRoutesProps): React.ReactElement {
  if (currentPath === '/' || currentPath === '') {
    return <HomePage />;
  }
  if (currentPath === '/news') {
    return <NewsPage />;
  }
  if (currentPath.startsWith('/news/')) {
    const slug = safeDecodeUriSegment(currentPath.slice('/news/'.length));
    return <NewsArticlePage slug={slug} />;
  }
  if (currentPath === '/world' || currentPath === '/atlas') {
    return <WorldAtlasPage />;
  }
  if (currentPath === '/armory') {
    return <ArmoryProfilePage />;
  }
  if (currentPath.startsWith('/armory/')) {
    const characterName = safeDecodeUriSegment(currentPath.slice('/armory/'.length));
    return <ArmoryProfilePage characterName={characterName} />;
  }
  if (currentPath === '/guides') {
    return <AboutAndGuidesPage />;
  }
  if (currentPath === '/media') {
    return <MediaGalleryPage />;
  }
  if (currentPath === '/status') {
    return <ServerStatusPage />;
  }
  if (currentPath === '/leaderboards') {
    return <LeaderboardsPage />;
  }
  if (currentPath === '/store') {
    return <WebStorePage />;
  }
  if (currentPath === '/download') {
    return <DownloadPage />;
  }

  return <HomePage />;
}
