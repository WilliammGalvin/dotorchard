// @ts-check

/** @type {import('@docusaurus/types').Config} */
const config = {
  title: 'dot.orchard',
  tagline: 'A human-readable data format and C++23 library',
  url: 'https://williammgalvin.github.io',
  baseUrl: '/dotorchard/',
  organizationName: 'WilliammGalvin',
  projectName: 'dotorchard',
  trailingSlash: false,
  onBrokenLinks: 'throw',
  markdown: {
    hooks: {
      onBrokenMarkdownLinks: 'throw',
    },
  },

  i18n: {
    defaultLocale: 'en',
    locales: ['en'],
  },

  presets: [
    [
      'classic',
      /** @type {import('@docusaurus/preset-classic').Options} */
      ({
        docs: {
          path: 'content',
          routeBasePath: '/',
          sidebarPath: require.resolve('./sidebars.js'),
          editUrl:
            'https://github.com/WilliammGalvin/dotorchard/edit/develop/docs/content/',
        },
        blog: false,
        pages: false,
        theme: {
          customCss: require.resolve('./src/css/custom.css'),
        },
      }),
    ],
  ],

  themeConfig:
    /** @type {import('@docusaurus/preset-classic').ThemeConfig} */
    ({
      navbar: {
        title: 'dot.orchard',
        items: [
          {
            type: 'docSidebar',
            sidebarId: 'docs',
            position: 'left',
            label: 'Documentation',
          },
          {
            href: 'https://github.com/WilliammGalvin/dotorchard',
            label: 'GitHub',
            position: 'right',
          },
        ],
      },
      footer: {
        style: 'dark',
        links: [
          {
            title: 'Documentation',
            items: [
              { label: 'Introduction', to: '/' },
              { label: 'File format', to: '/format' },
              { label: 'Schemas', to: '/schema' },
            ],
          },
          {
            title: 'Tools',
            items: [
              { label: 'CLI', to: '/cli' },
              { label: 'Code generation', to: '/codegen' },
              { label: 'Typed models', to: '/typed-model' },
            ],
          },
          {
            title: 'Project',
            items: [
              {
                label: 'GitHub',
                href: 'https://github.com/WilliammGalvin/dotorchard',
              },
              {
                label: 'Releases',
                href: 'https://github.com/WilliammGalvin/dotorchard/releases',
              },
            ],
          },
        ],
        copyright: `Copyright © ${new Date().getFullYear()} dot.orchard contributors.`,
      },
      prism: {
        additionalLanguages: ['bash', 'cpp', 'json'],
      },
    }),
};

module.exports = config;
